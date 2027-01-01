#pragma once

// What a spell tome does in the hands: light breaks out between its open pages in moving rays, shines on the reader, and in the end the book falls
// apart into specks of that light. The Reader moves the book and says how far it is; all of this is only seen (and heard).
namespace Tome
{
	// (read by tools/make_tome.py, which makes the model of all this)
	inline constexpr int kDustShapes = 13;
	inline constexpr int kDustEach = 64;
	inline constexpr int kRayShapes = 4;
	inline constexpr int kRaysEach = 7;
	inline constexpr int kVeilShapes = 2;
	inline constexpr int kVeilsEach = 3;
	inline constexpr int kHalos = 3;
	// the sheets of light on the open pages: lines across a page, from the gutter (0) to its edge (1)
	inline constexpr float kColumns[]{ 0.0f, 0.02f, 0.045f, 0.075f, 0.11f, 0.16f, 0.25f, 0.4f, 0.55f, 0.7f, 0.85f, 1.0f };

	// the school of magic a spell belongs to: it has the light's color
	int         SchoolOf(const RE::SpellItem* a_spell);
	const char* Name(int a_school);
	std::string Model(int a_school);  // the game's own tome of that school

	// A tome's model is about to be shown: its shapes get what they need to glow and to fall apart.
	void Take(RE::NiAVObject* a_model, int a_school);

	// How bright its light is and how much of the book is gone, both 0..1.
	void Set(float a_glow, float a_gone);

	void Spoil();  // its light is out for good: what is left falls apart as ashes

	// The Reader is done with it. What is still in the air goes by itself; a book that was falling apart does so to the end.
	void Let();
	void Drop();  // everything at once

	bool Falling();  // the book is falling apart (its model is still needed)
	bool Busy();     // there is something to see

	void Tick(float a_delta, RE::NiNode* a_stand);  // once a frame, main thread; a_stand: a node whose space is the world's
}
