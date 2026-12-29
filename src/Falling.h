#pragma once

// An item let go in the air: its reference, its model and its collision go where the hands had it, then the game's physics
// has it. Main thread.
namespace Falling
{
	inline constexpr float kGravity = 686.0f;  // the game's (units a second, each second)

	// is there anything in the model the physics can move?
	bool Can(RE::NiAVObject* a_root);

	// a_world: where its model is now; a_velocity: units a second, a_spin: radians a second
	bool Let(RE::TESObjectREFR* a_ref, const RE::NiTransform& a_world, const RE::NiPoint3& a_velocity, const RE::NiPoint3& a_spin);

	// The way down of the one let go last. For the first moments the game may still draw parts of it as it lay before (a book's
	// covers are two bodies on a hinge, each with a bone of its own).
	struct Way
	{
		RE::NiTransform pose;            // where the model is by now
		bool            drawn{ false };  // ... and the game draws it there
	};
	std::optional<Way> Follow(float a_delta);  // once a frame; none: it's gone

	// looks after the last one for a moment: an item that hangs in the air is pushed once more
	void Tick(float a_delta);
	void Reset();
}
