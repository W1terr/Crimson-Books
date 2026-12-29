#include "AnimClips.h"

#include "BodyMath.h"

namespace AnimClips
{
	namespace
	{
		// a rotation vector (axis times radians)
		RE::NiMatrix3 Exp(const RE::NiPoint3& a_v)
		{
			const float angle = M::Length(a_v);
			return angle < 1e-6f ? M::Identity() : M::AxisAngle(a_v * (1.0f / angle), angle);
		}

		struct Between
		{
			const Clips::Frame* a;
			const Clips::Frame* b;
			float               f;  // how far between them
		};

		// the two frames around a time
		Between Frames(const Clips::Clip& a_clip, float a_time)
		{
			static const Clips::Frame none{};
			if (a_clip.frames.empty()) {
				return { &none, &none, 0.0f };
			}
			const auto  last = a_clip.frames.size() - 1;
			const float frame = std::clamp(a_time * Clips::kFps, 0.0f, static_cast<float>(last));
			const auto  a = std::min(static_cast<std::size_t>(frame), last);
			return { &a_clip.frames[a], &a_clip.frames[std::min(a + 1, last)], frame - static_cast<float>(a) };
		}
	}

	void Sample(const Clips::Clip& a_clip, float a_time, Pose& a_out)
	{
		const auto [a, b, f] = Frames(a_clip, a_time);
		for (std::size_t i = 0; i < a_out.size(); ++i) {
			a_out[i] = M::ToMatrix(M::Slerp(a->bones[i], b->bones[i], f));
		}
	}

	void Sample(const Clips::Clip& a_clip, float a_time, Legs& a_out)
	{
		const auto [a, b, f] = Frames(a_clip, a_time);
		a_out.hips = M::Lerp(a->hips, b->hips, f);
		for (std::size_t i = 0; i < a_out.rotate.size(); ++i) {
			a_out.rotate[i] = M::ToMatrix(M::Slerp(a->legs[i], b->legs[i], f));
		}
	}

	void Sample(const Clips::Clip& a_clip, float a_time, Item& a_out)
	{
		const auto [a, b, f] = Frames(a_clip, a_time);
		for (std::size_t side = 0; side < 2; ++side) {
			const auto& from = a->hands[side];
			const auto& to = b->hands[side];
			auto&       hand = a_out.hands[side];
			hand.wrist = M::Lerp(from.wrist, to.wrist, f);
			hand.rotate = M::ToMatrix(M::Slerp(from.rotate, to.rotate, f));
			hand.grip = M::Lerp(from.grip, to.grip, f);
			hand.holds = std::lerp(from.holds, to.holds, f);
			hand.behind = std::lerp(from.behind, to.behind, f);
		}
		a_out.opened = std::lerp(a->opened, b->opened, f);
		a_out.time = std::lerp(a->time, b->time, f);
		a_out.cover = std::lerp(a->cover, b->cover, f);
		a_out.shown = a->shown && b->shown ? 1.0f : 0.0f;
	}

	void Blend(Legs& a_inout, const Legs& a_other, float a_t)
	{
		if (a_t <= 0.0f) {
			return;
		}
		if (a_t >= 1.0f) {
			a_inout = a_other;
			return;
		}
		a_inout.hips = M::Lerp(a_inout.hips, a_other.hips, a_t);
		for (int i = 0; i < Clips::kLegCount; ++i) {
			a_inout.rotate[i] = M::Slerp(a_inout.rotate[i], a_other.rotate[i], a_t);
		}
	}

	void Blend(Pose& a_inout, const Pose& a_other, float a_t)
	{
		if (a_t <= 0.0f) {
			return;
		}
		if (a_t >= 1.0f) {
			a_inout = a_other;
			return;
		}
		for (int i = 0; i < Clips::kBoneCount; ++i) {
			a_inout[i] = M::Slerp(a_inout[i], a_other[i], a_t);
		}
	}

	void Blend(Item& a_inout, const Item& a_other, float a_t)
	{
		if (a_t <= 0.0f) {
			return;
		}
		if (a_t >= 1.0f) {
			a_inout = a_other;
			return;
		}
		const auto mix = [a_t](float& a_value, float a_to) { a_value += (a_to - a_value) * a_t; };
		for (int side = 0; side < 2; ++side) {
			auto&       hand = a_inout.hands[side];
			const auto& other = a_other.hands[side];
			hand.wrist = M::Lerp(hand.wrist, other.wrist, a_t);
			hand.rotate = M::Slerp(hand.rotate, other.rotate, a_t);
			hand.grip = M::Lerp(hand.grip, other.grip, a_t);
			mix(hand.holds, other.holds);
			mix(hand.behind, other.behind);
		}
		mix(a_inout.opened, a_other.opened);
		mix(a_inout.time, a_other.time);
		mix(a_inout.cover, a_other.cover);
		a_inout.shown = a_other.shown;
	}

	void Grip(Pose& a_pose, Item& a_item, bool a_left, float a_time)
	{
		if (!a_left && a_time >= 1.0f) {
			return;
		}
		// Left and right bones of the skeleton mirror each other across their own x too, but for the forearm's twist bones
		// (half a turn off). The back's lower bones stay nearer to where the legs have them.
		const auto mirrored = [](const RE::NiMatrix3& a_rotate, bool a_twist = false) {
			RE::NiMatrix3 result = a_rotate;
			for (int row = 0; row < 3; ++row) {
				for (int column = 0; column < 3; ++column) {
					if ((row == 0) != (column == (a_twist ? 1 : 0))) {
						result.entry[row][column] = -result.entry[row][column];
					}
				}
			}
			return result;
		};
		constexpr int                      kArm = Clips::kRightArm - Clips::kLeftArm;
		constexpr std::array<float, Clips::kLeftArm> kSpine{ 0.5f, 0.75f, 1.0f, 1.0f, 1.0f };
		static_assert(Clips::kRightArm + kArm == Clips::kBoneCount);
		Pose other;
		for (int i = 0; i < Clips::kLeftArm; ++i) {
			other[i] = M::Slerp(a_pose[i], mirrored(a_pose[i]), kSpine[i]);
		}
		for (int i = 0; i < kArm; ++i) {
			const bool twist = i == 3 || i == 4;
			other[Clips::kLeftArm + i] = mirrored(a_pose[Clips::kRightArm + i], twist);
			other[Clips::kRightArm + i] = mirrored(a_pose[Clips::kLeftArm + i], twist);
		}
		auto hands = a_item.hands;
		std::swap(hands[0], hands[1]);
		for (auto& hand : hands) {
			hand.wrist.x = -hand.wrist.x;
			hand.grip.x = -hand.grip.x;
			hand.rotate = mirrored(hand.rotate);
		}
		if (a_time >= 1.0f) {
			a_pose = other;
			a_item.hands = hands;
			return;
		}
		const auto part = [a_time](float a_from, float a_to) { return M::Smooth((a_time - a_from) / (a_to - a_from)); };
		const float all = a_left ? part(0.0f, 1.0f) : 1.0f - part(0.0f, 1.0f);       // 1: mirrored
		const float comes = part(0.0f, 0.48f);                                       // the new hand's arm
		const float leaves = part(0.62f, 1.0f);                                      // the old one's
		const float left = a_left ? comes : 1.0f - leaves;
		const float right = a_left ? leaves : 1.0f - comes;
		for (int i = 0; i < Clips::kBoneCount; ++i) {
			a_pose[i] = M::Slerp(a_pose[i], other[i], i < Clips::kLeftArm ? all : i < Clips::kRightArm ? left : right);
		}
		const int now = a_left ? 0 : 1;
		a_item.hands[0] = hands[0];  // (the right one's as in the clip)
		a_item.hands[now].holds *= part(0.3f, 0.5f);
		a_item.hands[1 - now].holds *= 1.0f - part(0.5f, 0.64f);
	}

	void FitThickness(Pose& a_pose, Item& a_item, float a_back)
	{
		const bool  thin = a_back > Clips::kFitBookBack;
		const float most = thin ? Clips::kThinBack : Clips::kThickBack;
		const float amount = std::clamp((a_back - Clips::kFitBookBack) / (most - Clips::kFitBookBack), 0.0f, 1.25f);
		if (amount < 0.02f) {
			return;
		}
		const auto& grips = thin ? Clips::thinBook : Clips::thickBook;
		for (int side = 0; side < 2; ++side) {
			auto&       hand = a_item.hands[side];
			const float w = amount * hand.behind;
			if (w <= 0.001f) {
				continue;
			}
			const auto& open = side == 1 ? grips.rightOpen : grips.leftOpen;
			const auto& closed = side == 1 ? grips.rightClosed : open;
			const auto  mix = [&](const RE::NiPoint3& a_closed, const RE::NiPoint3& a_open) { return M::Lerp(a_closed, a_open, a_item.opened) * w; };
			hand.wrist += mix(closed.shift, open.shift);
			hand.rotate = Exp(mix(closed.turn, open.turn)) * hand.rotate;
			const int           bone = side == 1 ? Clips::kRightHand : Clips::kLeftHand;
			const RE::NiMatrix3 base = a_pose[bone];
			for (int i = 0; i < 15; ++i) {
				a_pose[bone + 1 + i] = base * Exp(mix(closed.fingers[i], open.fingers[i])) * base.Transpose() * a_pose[bone + 1 + i];
			}
		}
	}

	void Breathe(Pose& a_pose, float a_seconds)
	{
		// (Spine1 and Spine2, relative to the 3D root; the arms hang on Spine2, the head keeps its own direction)
		const float         breath = 0.9f * M::kDegrees * std::sin(a_seconds * 2.0f * M::kPi / 4.4f);
		const float         sway = 0.5f * M::kDegrees * std::sin(a_seconds * 2.0f * M::kPi / 9.7f);
		const RE::NiMatrix3 turn = M::AxisAngle({ 1.0f, 0.0f, 0.0f }, breath) * M::AxisAngle({ 0.0f, 0.0f, 1.0f }, sway);
		a_pose[1] = M::Slerp(M::Identity(), turn, 0.5f) * a_pose[1];
		a_pose[2] = turn * a_pose[2];
	}

	RE::NiTransform TrackBone(const Clips::Track& a_track, int a_bone, float a_time)
	{
		RE::NiTransform result;
		if (a_track.frames <= 0) {
			return result;
		}
		const float x = std::clamp(a_time / a_track.duration, 0.0f, 1.0f) * static_cast<float>(a_track.frames - 1);
		const int   a = std::min(static_cast<int>(x), a_track.frames - 1);
		const int   b = std::min(a + 1, a_track.frames - 1);
		const auto  at = [&](int a_frame) -> const auto& {
			return a_track.places[static_cast<std::size_t>(a_frame) * a_track.bones.size() + static_cast<std::size_t>(a_bone)];
		};
		result.translate = M::Lerp(at(a).at, at(b).at, x - static_cast<float>(a));
		result.rotate = M::ToMatrix(M::Slerp(at(a).rotate, at(b).rotate, x - static_cast<float>(a)));
		return result;
	}

	float CoverTime(const Clips::Clip& a_clip, float a_cover)
	{
		for (std::size_t i = 0; i < a_clip.frames.size(); ++i) {
			if (a_clip.frames[i].cover <= a_cover + 0.001f) {
				return static_cast<float>(i) / Clips::kFps;
			}
		}
		return a_clip.duration;
	}

	int Index(std::string_view a_name)
	{
		for (int i = 0; i < Clips::kBoneCount; ++i) {
			if (a_name == Clips::kBones[i].name) {
				return i;
			}
		}
		return -1;
	}
}
