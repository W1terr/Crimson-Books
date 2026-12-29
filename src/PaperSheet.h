#pragma once

#include "MathUtil.h"

// A letter's sheet as paper: a grid of points between the hand that holds a corner and the free edges. Each point is
// pulled to where a stiff sheet in that hand would have it, the more the closer it is to the hand; what the hand does
// (turning, swinging, walking) and the air bend the rest, and the paper swings back. The points keep their distances:
// it bends, it doesn't stretch. No engine code in here (it is tuned outside the game).
//
// The sheet's space: x to the reader's right, y up, z towards the reader while its front is read; its middle at 0.
class PaperSheet
{
public:
	using NiPoint3 = RE::NiPoint3;
	using NiMatrix3 = RE::NiMatrix3;
	using NiTransform = RE::NiTransform;

	static constexpr int kColumns = 5;
	static constexpr int kRows = 9;

	struct Hands
	{
		float left{ 0.0f };  // how much each hand holds its lower corner (0..1)
		float right{ 1.0f };
		float    free{ 0.0f };  // ... and how much it is only held at this place (another hand has drawn it off)
		NiPoint3 at;
		float    wide{ -1.0f };  // the sheet lies on its right side (a map): the hands are at its left corners, so far from them (-1: it doesn't)
	};

	// what the paper does at a place of the stiff sheet: how far it moves and how it turns (world)
	struct Bend
	{
		NiPoint3  move;
		NiMatrix3 turn;
	};

	// a_sheet: the stiff sheet in the world; a_wind: world units a second; a_strength: 0..2, 1 = very limp paper
	void Step(const NiTransform& a_sheet, float a_halfWidth, float a_halfHeight, const Hands& a_hands, const NiPoint3& a_wind, float a_strength, float a_delta)
	{
		using namespace MathUtil;
		const float scale = std::max(a_sheet.scale, 0.01f);
		halfWidth = std::max(a_halfWidth, 1.0f);
		halfHeight = std::max(a_halfHeight, 1.0f);
		SetHands(a_hands);
		const NiPoint3 travelled = known ? (a_sheet.translate - origin) / scale : NiPoint3{};
		if (!known || travelled.Length() > kJump) {
			Start(a_sheet, a_strength);
			return;
		}
		if (a_delta <= 0.0f) {
			// (no time passed: it stays bent as it is, wherever the hand has it)
			const NiMatrix3 turned = a_sheet.rotate * rotation.Transpose();
			for (int i = 0; i < kPoints; ++i) {
				points[i] = turned * points[i];
				speeds[i] = turned * speeds[i];
			}
			origin = a_sheet.translate;
			rotation = a_sheet.rotate;
			return;
		}
		const float delta = std::min(a_delta, kLongest);
		const int   steps = std::max(1, static_cast<int>(std::ceil(delta / kStep)));
		const float h = delta / static_cast<float>(steps);
		const Quat  from = ToQuat(rotation);
		const Quat  to = ToQuat(a_sheet.rotate);

		std::array<NiPoint3, kPoints> goal;
		std::array<NiPoint3, kPoints> before = Goals(rotation, {});
		for (int s = 1; s <= steps; ++s) {
			const float     t = static_cast<float>(s) / static_cast<float>(steps);
			const NiMatrix3 turn = s == steps ? a_sheet.rotate : ToMatrix(Slerp(from, to, t));
			goal = Goals(turn, travelled * t);
			// what the paper is used to pulls no more: it hangs quietly while it's read, and sags when it is turned
			const NiPoint3 down = turn.Transpose() * NiPoint3{ 0.0f, 0.0f, -kGravity };
			usual += (down - usual) * (1.0f - std::exp(-h / kUsedTo));
			Substep(goal, before, turn * (down - usual), a_wind / scale, std::max(a_strength, 0.05f), h);
			before = goal;
		}
		bool sane = true;
		for (int i = 0; i < kPoints; ++i) {
			points[i] = points[i] - travelled;
			sane = sane && std::isfinite(points[i].Length()) && std::isfinite(speeds[i].Length());
		}
		origin = a_sheet.translate;
		rotation = a_sheet.rotate;
		if (!sane) {
			Start(a_sheet, a_strength);
		}
	}

	// folded, or still in the pocket: stiff, but it goes on from here with the speed the hand gives it
	void Carry(const NiTransform& a_sheet, float a_halfWidth, float a_halfHeight, const Hands& a_hands, float a_strength, float a_delta)
	{
		const bool      had = known;
		const NiPoint3  from = origin;
		const NiMatrix3 before = rotation;
		halfWidth = std::max(a_halfWidth, 1.0f);
		halfHeight = std::max(a_halfHeight, 1.0f);
		SetHands(a_hands);
		Start(a_sheet, a_strength);
		const NiPoint3 travelled = (a_sheet.translate - from) / std::max(a_sheet.scale, 0.01f);
		if (had && a_delta > 0.0f && travelled.Length() < kJump) {
			const auto last = Goals(before, {});
			for (int i = 0; i < kPoints; ++i) {
				speeds[i] = (points[i] + travelled - last[i]) / a_delta;
			}
		}
	}

	// It lies on another sheet: bent as that one is where it lies (a_place, in that one's space). Taken off it goes on from there.
	void LieOn(const PaperSheet& a_under, const NiTransform& a_sheet, const NiTransform& a_place)
	{
		*this = a_under;
		origin = a_sheet.translate;
		rotation = a_sheet.rotate;
		for (int r = 0; r < kRows; ++r) {
			for (int c = 0; c < kColumns; ++c) {
				const NiPoint3 flat = Flat(c, r);
				const NiPoint3 there = a_place.translate + a_place.rotate * flat;
				points[Index(c, r)] = rotation * flat + a_under.At(there.x, there.y).move;
			}
		}
	}

	// Two sheets touch: neither goes through the other. a_side: where this one is, 1 = on the other's front, -1 = on its back
	// (less: not so firmly, 0: anywhere), a_apart: so far. What a hand holds stays in it, the free paper gives way.
	void KeepOff(PaperSheet& a_other, float a_scale, float a_side, float a_apart)
	{
		if (!known || !a_other.known || a_side == 0.0f) {
			return;
		}
		const NiPoint3 between = (origin - a_other.origin) / std::max(a_scale, 0.01f);
		for (int pass = 0; pass < 4; ++pass) {
			PushOff(a_other, between, a_side, a_apart);
			a_other.PushOff(*this, NiPoint3{} - between, -a_side, a_apart);
		}
	}

	// a_x, a_y: on the stiff sheet
	Bend At(float a_x, float a_y) const
	{
		using namespace MathUtil;
		const float x = std::clamp((a_x / halfWidth + 1.0f) * 0.5f, 0.0f, 1.0f) * (kColumns - 1);
		const float y = std::clamp((a_y / halfHeight + 1.0f) * 0.5f, 0.0f, 1.0f) * (kRows - 1);
		const int   column = std::min(static_cast<int>(x), kColumns - 2);
		const int   row = std::min(static_cast<int>(y), kRows - 2);
		const float u = x - static_cast<float>(column);
		const float v = y - static_cast<float>(row);
		NiPoint3    move, right, up;
		for (int k = 0; k < 4; ++k) {
			const int   c = column + (k & 1);
			const int   r = row + (k >> 1);
			const float w = ((k & 1) ? u : 1.0f - u) * ((k >> 1) ? v : 1.0f - v);
			move += (points[Index(c, r)] - rotation * Flat(c, r)) * w;
			right += (points[Index(std::min(c + 1, kColumns - 1), r)] - points[Index(std::max(c - 1, 0), r)]) * w;
			up += (points[Index(c, std::min(r + 1, kRows - 1))] - points[Index(c, std::max(r - 1, 0))]) * w;
		}
		const NiPoint3 across = Normalized(right, Column(rotation, 0));
		const NiPoint3 out = Normalized(across.Cross(up), Column(rotation, 2));
		return { move, FromColumns(across, out.Cross(across), out) * rotation.Transpose() };
	}

	// for the tuning: a point relative to the sheet's middle (world axes)
	const NiPoint3& Point(int a_column, int a_row) const { return points[Index(a_column, a_row)]; }
	NiPoint3        Flat(int a_column, int a_row) const
	{
		return { (static_cast<float>(a_column) / (kColumns - 1) * 2.0f - 1.0f) * halfWidth, (static_cast<float>(a_row) / (kRows - 1) * 2.0f - 1.0f) * halfHeight, 0.0f };
	}

private:
	static constexpr int kPoints = kColumns * kRows;

	static constexpr float kStep = 1.0f / 240.0f;
	static constexpr float kLongest = 0.1f;     // a slower frame than this: the paper loses time
	static constexpr float kJump = 60.0f;       // moved further than this in a frame: put there, not swung there
	static constexpr float kGravity = 240.0f;   // (the game's is 687: the paper holds itself)
	static constexpr float kUsedTo = 1.2f;      // seconds
	static constexpr float kSpring = 95.0f;     // at the farthest corner: 1.5 swings a second
	static constexpr float kSpringNear = 900.0f;  // ... close to the hand
	static constexpr float kCalm = 0.6f;        // how fast the swinging dies down: 1 = it only comes back, less = it swings past
	static constexpr float kAir = 5.0f;         // the air holds the flat side (a second)
	static constexpr float kStiff = 0.10f;      // against bending, every step
	static constexpr float kStiffCrease = 0.05f;  // ... where the letter was folded
	static constexpr float kStiffMost = 0.35f;    // (more would swing by itself)
	static constexpr float kHeldFull = 5.0f;    // from the corner: under the thumb and in front of the fingers
	static constexpr float kHeldNone = 9.5f;
	static constexpr float kCurl = 0.9f;        // the farthest corner bends back a little by itself
	static constexpr float kMost = 0.5f;        // of the distance to the hand

	static constexpr float kApartBeside = 2.5f;   // two sheets: so much less apart a unit beside the other one's edge

	static constexpr int Index(int a_column, int a_row) { return a_row * kColumns + a_column; }

	// the four points round a place on the stiff sheet, and how much of each
	std::array<std::pair<int, float>, 4> Around(float a_x, float a_y) const
	{
		const float x = MathUtil::Clamp01((a_x / halfWidth + 1.0f) * 0.5f) * (kColumns - 1);
		const float y = MathUtil::Clamp01((a_y / halfHeight + 1.0f) * 0.5f) * (kRows - 1);
		const int   column = std::min(static_cast<int>(x), kColumns - 2);
		const int   row = std::min(static_cast<int>(y), kRows - 2);
		const float u = x - static_cast<float>(column);
		const float v = y - static_cast<float>(row);
		return { { { Index(column, row), (1.0f - u) * (1.0f - v) }, { Index(column + 1, row), u * (1.0f - v) }, { Index(column, row + 1), (1.0f - u) * v },
			{ Index(column + 1, row + 1), u * v } } };
	}

	// this sheet's points out of the other one's surface (a_from: this one's middle from the other's)
	void PushOff(PaperSheet& a_other, const NiPoint3& a_from, float a_side, float a_apart)
	{
		const NiPoint3  out = MathUtil::Column(a_other.rotation, 2) * (a_side < 0.0f ? -1.0f : 1.0f);
		const NiMatrix3 flat = a_other.rotation.Transpose();
		for (int i = 0; i < kPoints; ++i) {
			const NiPoint3 at = a_from + points[i];
			NiPoint3       on = flat * at;
			// (the other one is bent: which place of it is under the point)
			NiPoint3 under;
			for (const auto& [k, w] : a_other.Around(on.x, on.y)) {
				under += (a_other.points[k] - a_other.rotation * a_other.Flat(k % kColumns, k / kColumns)) * w;
			}
			const NiPoint3 moved = flat * under;
			on.x -= moved.x;
			on.y -= moved.y;
			const float besideX = std::max(std::abs(on.x) - a_other.halfWidth, 0.0f);
			const float besideY = std::max(std::abs(on.y) - a_other.halfHeight, 0.0f);
			const auto  round = a_other.Around(on.x, on.y);
			NiPoint3    surface;
			float       gives = 0.0f;
			float       shared = 0.0f;
			for (const auto& [k, w] : round) {
				surface += a_other.points[k] * w;
				gives += w * (1.0f - a_other.held[k]);
				shared += w * w * (1.0f - a_other.held[k]);
			}
			const float in = a_apart - kApartBeside * std::sqrt(besideX * besideX + besideY * besideY) - (at - surface).Dot(out);
			const float mine = 1.0f - held[i];
			if (in <= 0.0f || mine + gives < 0.05f) {
				continue;
			}
			const NiPoint3 push = out * (in * std::min(std::abs(a_side), 1.0f) / (mine + gives));
			points[i] += push * mine;
			if (shared > 0.01f) {
				for (const auto& [k, w] : round) {
					a_other.points[k] = a_other.points[k] - push * (gives * w * (1.0f - a_other.held[k]) / shared);
				}
			}
		}
	}

	void SetHands(const Hands& a_hands)
	{
		const float longest = std::sqrt(4.0f * (halfWidth * halfWidth + halfHeight * halfHeight));
		const float left = MathUtil::Clamp01(a_hands.left);
		const float right = std::max(MathUtil::Clamp01(a_hands.right), left > 0.5f ? 0.0f : 1.0f);  // (nobody has it yet: the right one)
		const float free = MathUtil::Clamp01(a_hands.free);
		const bool  wide = a_hands.wide >= 0.0f;
		const NiPoint3 rightCorner = wide ? NiPoint3{ -halfWidth + a_hands.wide, -halfHeight, 0.0f } : NiPoint3{ halfWidth, -halfHeight, 0.0f };
		const NiPoint3 leftCorner = wide ? NiPoint3{ -halfWidth + a_hands.wide, halfHeight, 0.0f } : NiPoint3{ -halfWidth, -halfHeight, 0.0f };
		for (int r = 0; r < kRows; ++r) {
			for (int c = 0; c < kColumns; ++c) {
				const NiPoint3 at = Flat(c, r);
				const float    toRight = (at - rightCorner).Length();
				const float    toLeft = (at - leftCorner).Length();
				const auto     grip = [](float a_far) { return 1.0f - MathUtil::Smooth((a_far - kHeldFull) / (kHeldNone - kHeldFull)); };
				const int      i = Index(c, r);
				held[i] = std::max(grip(toRight) * right, grip(toLeft) * left);
				away[i] = std::lerp(toRight, std::min(toRight, toLeft), left * right);
				away[i] = std::lerp(toLeft, away[i], right);
				if (free > 0.0f) {
					const float toFree = (at - NiPoint3{ a_hands.at.x, a_hands.at.y, 0.0f }).Length();
					held[i] = std::lerp(held[i], grip(toFree), free);
					away[i] = std::lerp(away[i], toFree, free);
				}
				loose[i] = MathUtil::Clamp01((away[i] - kHeldFull) / (longest - kHeldFull));
			}
		}
	}

	std::array<NiPoint3, kPoints> Goals(const NiMatrix3& a_turn, const NiPoint3& a_at) const
	{
		std::array<NiPoint3, kPoints> goals;
		for (int r = 0; r < kRows; ++r) {
			for (int c = 0; c < kColumns; ++c) {
				const int i = Index(c, r);
				NiPoint3  flat = Flat(c, r);
				flat.z -= kCurl * curl * loose[i] * loose[i];
				goals[i] = a_at + a_turn * flat;
			}
		}
		return goals;
	}

	void Start(const NiTransform& a_sheet, float a_strength)
	{
		curl = std::min(a_strength, 1.0f);
		origin = a_sheet.translate;
		rotation = a_sheet.rotate;
		points = Goals(rotation, {});
		speeds = {};
		usual = rotation.Transpose() * NiPoint3{ 0.0f, 0.0f, -kGravity };
		known = true;
	}

	NiPoint3 Normal(int a_column, int a_row) const
	{
		const NiPoint3 right = points[Index(std::min(a_column + 1, kColumns - 1), a_row)] - points[Index(std::max(a_column - 1, 0), a_row)];
		const NiPoint3 up = points[Index(a_column, std::min(a_row + 1, kRows - 1))] - points[Index(a_column, std::max(a_row - 1, 0))];
		return MathUtil::Normalized(right.Cross(up));
	}

	void Distance(int a_a, int a_b, float a_rest)
	{
		const float wa = 1.0f - held[a_a];
		const float wb = 1.0f - held[a_b];
		if (wa + wb < 1e-3f) {
			return;
		}
		const NiPoint3 between = points[a_b] - points[a_a];
		const float    length = between.Length();
		if (length < 1e-4f) {
			return;
		}
		const NiPoint3 fix = between * ((length - a_rest) / (length * (wa + wb)));
		points[a_a] += fix * wa;
		points[a_b] = points[a_b] - fix * wb;
	}

	void Straighten(int a_a, int a_middle, int a_b, float a_stiff)
	{
		const NiPoint3 fix = ((points[a_a] + points[a_b]) * 0.5f - points[a_middle]) * a_stiff;
		points[a_middle] += fix * (0.5f * (1.0f - held[a_middle]));
		points[a_a] = points[a_a] - fix * (0.25f * (1.0f - held[a_a]));
		points[a_b] = points[a_b] - fix * (0.25f * (1.0f - held[a_b]));
	}

	void Substep(const std::array<NiPoint3, kPoints>& a_goal, const std::array<NiPoint3, kPoints>& a_before, const NiPoint3& a_pull, const NiPoint3& a_wind,
		float a_strength, float a_h)
	{
		const auto  last = points;
		const float air = 1.0f - std::exp(-kAir * a_h);
		const float soft = a_strength * a_strength;
		const float calm = std::exp(-2.0f * kCalm * std::sqrt(kSpring / soft) * a_h);
		for (int r = 0; r < kRows; ++r) {
			for (int c = 0; c < kColumns; ++c) {
				const int      i = Index(c, r);
				const NiPoint3 carried = (a_goal[i] - a_before[i]) / a_h;
				const NiPoint3 normal = Normal(c, r);
				const float    closeBy = 1.0f - loose[i];
				const float    spring = std::lerp(kSpring, kSpringNear, closeBy * closeBy * closeBy) / soft;
				NiPoint3       v = speeds[i];
				v += ((a_goal[i] - points[i]) * (spring / (1.0f + spring * a_h * a_h)) + a_pull * loose[i]) * a_h;
				v = carried + (v - carried) * calm;
				v = v - normal * (normal.Dot(v - a_wind) * air * loose[i]);
				speeds[i] = v;
				points[i] += v * a_h;
			}
		}
		const float across = 2.0f * halfWidth / (kColumns - 1);
		const float upward = 2.0f * halfHeight / (kRows - 1);
		const float skew = std::sqrt(across * across + upward * upward);
		const float stiff = std::min(kStiff / soft, kStiffMost);
		const float crease = std::min(kStiffCrease / soft, kStiffMost);
		for (int pass = 0; pass < 4; ++pass) {
			for (int r = 0; r < kRows; ++r) {
				for (int c = 0; c < kColumns; ++c) {
					if (c > 0 && c + 1 < kColumns) {
						Straighten(Index(c - 1, r), Index(c, r), Index(c + 1, r), stiff);
					}
					if (r > 0 && r + 1 < kRows) {
						Straighten(Index(c, r - 1), Index(c, r), Index(c, r + 1), r == kRows / 2 ? crease : stiff);
					}
				}
			}
			for (int r = 0; r < kRows; ++r) {
				for (int c = 0; c < kColumns; ++c) {
					if (c + 1 < kColumns) {
						Distance(Index(c, r), Index(c + 1, r), across);
					}
					if (r + 1 < kRows) {
						Distance(Index(c, r), Index(c, r + 1), upward);
					}
					if (c + 1 < kColumns && r + 1 < kRows) {
						Distance(Index(c, r), Index(c + 1, r + 1), skew);
						Distance(Index(c + 1, r), Index(c, r + 1), skew);
					}
				}
			}
			for (int i = 0; i < kPoints; ++i) {
				points[i] = MathUtil::Lerp(points[i], a_goal[i], held[i] * held[i]);
			}
		}
		for (int i = 0; i < kPoints; ++i) {
			// (never folded over, whatever the hand does)
			const NiPoint3 off = points[i] - a_goal[i];
			const float    most = kMost * away[i];
			if (const float gone = off.Length(); gone > most) {
				points[i] = a_goal[i] + off * (most / gone);
			}
			speeds[i] = (points[i] - last[i]) / a_h;
		}
	}

	std::array<NiPoint3, kPoints> points{};  // from the sheet's middle (world axes, unscaled)
	std::array<NiPoint3, kPoints> speeds{};
	std::array<float, kPoints>    held{};   // 1: goes where the hand goes
	std::array<float, kPoints>    away{};   // from the hand
	std::array<float, kPoints>    loose{};  // 0 at the hand .. 1 at the farthest corner
	NiPoint3                      usual;    // the weight the paper is used to (the sheet's space)
	NiPoint3                      origin;
	NiMatrix3                     rotation;
	float                         halfWidth{ 8.4f };
	float                         halfHeight{ 11.1f };
	float                         curl{ 1.0f };
	bool                          known{ false };
};
