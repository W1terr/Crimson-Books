#pragma once

// 1st person is our camera at the eyes of the 3rd person body: only its arms are drawn then, with their sleeves and gloves,
// like the game's own 1st person has it. Every mesh on the body keeps its place, it only gets another list of triangles.
namespace Arms
{
	// Only the arms of this body from now on. Every frame while it lasts: armor that was loaded meanwhile is cut too.
	void Only(RE::NiAVObject* a_body);
	// the whole body again
	void Whole();
	bool On();
	void Tick();  // once a frame: what the renderer doesn't use any more is freed
}
