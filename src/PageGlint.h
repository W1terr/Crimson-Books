#pragma once

// A golden shimmer that passes once over what is read, with a few sparks and a quiet sound: the book has given its bonus (A Scholar's
// Habit). Made of the light spell's model. Main thread.
namespace PageGlint
{
	struct Scene
	{
		RE::NiPoint3 middle;  // of what is read (world)
		RE::NiPoint3 up;      // to its upper edge
		RE::NiPoint3 out;     // to the reader
		float        wide{ 17.0f };  // from the middle to its sides
		float        tall{ 11.0f };
		float        size{ 1.0f };  // the body's
	};

	void Begin();
	void Where(const Scene& a_scene);
	void Let();   // the rest of it fades
	void Drop();  // at once

	bool Busy();
	void Tick(float a_delta, RE::NiNode* a_stand);  // once a frame; a_stand: see Tome.h
}
