#pragma once

// A light spell for what is read: the magic gathers in a hand, passes over the page, and a small light stays over it until it is put out
// or the book is closed. The Reader moves the hand and says how much there is of both; all of this is only seen (and heard).
namespace BookLight
{
	// (read by tools/make_light.py, which makes the model of all this)
	inline constexpr int kMotes = 32;
	inline constexpr int kHandRays = 6;
	inline constexpr int kSwirls = 2;
	inline constexpr int kGlowsEach = 2;

	// the light spell the player knows (none: null): Candlelight or Magelight, else one that lights like them from another mod
	const RE::SpellItem* Known();

	// where it happens (world)
	struct Scene
	{
		RE::NiPoint3 hand;  // the palm's middle
		RE::NiPoint3 palm;  // where it looks
		RE::NiPoint3 page;  // the middle of what is read
		RE::NiPoint3 up;    // to its upper edge ..
		float        tall{ 11.0f };  // .. so far
		RE::NiPoint3 out;   // to the reader
		float        size{ 1.0f };  // the body's
	};

	void Begin(const RE::SpellItem* a_spell);  // it has the spell's color and sounds
	void Where(const Scene& a_scene);
	void Set(float a_hand, float a_lit);  // the magic in the hand, the light over the page: 0..1

	void Let();   // what there is goes out by itself
	void Drop();  // at once

	bool Busy();  // there is something to see
	void Tick(float a_delta, RE::NiNode* a_stand, float a_power);  // once a frame, main thread; a_stand: see Tome.h
}
