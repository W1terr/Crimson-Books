#pragma once

#include "Clips.h"

// The reading animations played by the mod on the 3rd person body (Clips.h; read from files, AnimFiles.h): sampled poses, blends between
// them, and where the item is in the hands.
namespace AnimClips
{
	using Pose = std::array<RE::NiMatrix3, Clips::kBoneCount>;
	// the lower body: local rotations of Clips::kLegs, NPC COM's local position
	struct Legs
	{
		std::array<RE::NiMatrix3, Clips::kLegCount> rotate;
		RE::NiPoint3                                hips;
	};

	// The item and the hands on it. The item's space: x right, y up the page, z to the reader, in body units (a book's origin
	// is its model's, a letter's the middle of the sheet).
	struct Item
	{
		struct Hand
		{
			RE::NiPoint3  wrist;           // the hand bone in the item's space
			RE::NiMatrix3 rotate;
			RE::NiPoint3  grip;            // where the fingertips are
			float         holds{ 0.0f };   // how much the hand belongs to the item (0: it goes its own way)
			float         behind{ 0.0f };  // how much the fingers are behind the book (its thickness matters to them)
		};
		std::array<Hand, 2> hands;           // left, right
		float               opened{ 0.0f };  // the grip: a closed book's .. an open one's
		float               time{ 0.0f };    // the book's own animation at that moment (seconds: opens, closes, the page)
		float               cover{ 0.0f };   // the front cover: closed .. open
		float               shown{ 0.0f };   // the item is in the hand (else in the pocket)
	};

	// a clip at a time (held at the ends)
	void Sample(const Clips::Clip& a_clip, float a_time, Pose& a_out);
	void Sample(const Clips::Clip& a_clip, float a_time, Legs& a_out);
	void Sample(const Clips::Clip& a_clip, float a_time, Item& a_out);
	// a_inout = a_inout blended towards a_other by a_t (0..1)
	void Blend(Pose& a_inout, const Pose& a_other, float a_t);
	void Blend(Legs& a_inout, const Legs& a_other, float a_t);
	void Blend(Item& a_inout, const Item& a_other, float a_t);

	// A letter's clips are made for the right hand: here the left one has it, everything mirrored (the letter itself isn't: its
	// text stays readable). a_time 0..1: on the way from the other grip, the new hand takes hold before the old one lets go.
	void Grip(Pose& a_pose, Item& a_item, bool a_left, float a_time);

	// the grips laid on a thinner or thicker book (a_back: the back of its right cover, book space)
	void FitThickness(Pose& a_pose, Item& a_item, float a_back);
	// the chest breathes (the reading poses hold still)
	void Breathe(Pose& a_pose, float a_seconds);

	// a bone of a book's or letter's own animation (held at the ends)
	RE::NiTransform TrackBone(const Clips::Track& a_track, int a_bone, float a_time);
	// the time a closing clip's cover is down to a_cover
	float CoverTime(const Clips::Clip& a_clip, float a_cover);
	// the bone's index in Clips::kBones, or -1
	int Index(std::string_view a_name);
}
