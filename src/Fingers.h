#pragma once

#include "AnimClips.h"
#include "PageFit.h"

// The fingers behind a letter, for the hands and gloves you wear (FingerFit.h).
namespace Fingers
{
	// how a hand holds the sheet (its space, body units)
	struct Grip
	{
		RE::NiPoint3  wrist;
		RE::NiMatrix3 rotate;
		float         halfWidth{ 0.0f };
		float         halfHeight{ 0.0f };
	};
	struct Turns
	{
		bool                         any{ false };
		std::array<RE::NiMatrix3, 4> turn;  // each finger's but the thumb, seen from the hand bone
	};

	// a_side: 0 left, 1 right; a_pose: the hand's pose while it holds the sheet
	Turns Fit(RE::NiAVObject* a_root, int a_side, const AnimClips::Pose& a_pose, const Grip& a_grip);
	void  Apply(AnimClips::Pose& a_pose, int a_side, const Turns& a_turns, float a_amount);

	// An open book, held as in a_pose: where the left hand goes (the book's space) for what is worn on that arm not to come
	// through the page.
	RE::NiPoint3 FitLeftArm(RE::NiAVObject* a_root, const AnimClips::Pose& a_pose, const RE::NiPoint3& a_wrist, const RE::NiMatrix3& a_rotate);
}
