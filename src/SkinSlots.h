#pragma once

#include "Clips.h"

// Some meshes (hands and sleeves, when the game loads them its other way) name no node for their finger and forearm twist
// bones. Which joint such a bone is, is found by where it lies from the hand (or the forearm) in the mesh's own rest pose:
// every mesh is made on the skeleton at rest. No engine code in here (it is tested outside the game).
namespace SkinSlots
{
	using RE::NiPoint3;

	constexpr int kFromHand = 5;            // in Clips::kBones, from an arm's first bone: the hand
	constexpr int kFingerBones = 15;        // ... after it
	constexpr int kForearm = 2;             // ... the forearm, its two twist bones after it
	constexpr int kTwistBones = 2;

	constexpr float kNearFinger = 0.9f;  // (the joints are 1.9 apart at the least)
	constexpr float kNearTwist = 2.0f;

	inline RE::NiTransform Rest(int a_bone)
	{
		const auto&     rest = Clips::kBones[static_cast<std::size_t>(a_bone)].rest;
		RE::NiTransform result;
		result.translate = { rest[0], rest[1], rest[2] };
		result.rotate = M::ToMatrix(M::Quat{ rest[6], rest[3], rest[4], rest[5] });
		return result;
	}

	// where a bone is at rest, seen from another one
	inline NiPoint3 RestFrom(int a_anchor, int a_bone)
	{
		const auto anchor = Rest(a_anchor);
		return anchor.rotate.Transpose() * (Rest(a_bone).translate - anchor.translate);
	}

	// The joint (in Clips::kBones) that lies there, seen from the arm's hand or forearm; a_size: of this skeleton's hand or
	// forearm against the ordinary one. -1: none.
	inline int Joint(int a_arm, bool a_hand, const NiPoint3& a_at, float a_size)
	{
		const int first = a_arm == 1 ? Clips::kRightArm : Clips::kLeftArm;
		const int anchor = first + (a_hand ? kFromHand : kForearm);
		const int count = a_hand ? kFingerBones : kTwistBones;
		int       result = -1;
		float     best = (a_hand ? kNearFinger : kNearTwist) * a_size;
		for (int i = 1; i <= count; ++i) {
			if (const float off = M::Length(RestFrom(anchor, anchor + i) * a_size - a_at); off < best) {
				best = off;
				result = anchor + i;
			}
		}
		return result;
	}
}
