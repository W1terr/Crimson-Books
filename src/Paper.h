#pragma once

#include <functional>

// The letter in the hands moves like paper: its two sides hang on a grid of bones of their own (PaperMesh.h) instead of
// the game's four, and the bones follow the simulated sheet (PaperSheet.h). The game skins it as any body: the page's
// picture (paper and text), its lighting and its motion vectors all go with it.
namespace Paper
{
	// the letter as it is held this frame
	struct Held
	{
		RE::NiAVObject* model{ nullptr };  // the letter's model, its own four bones as folded now
		RE::NiTransform world;             // where the model is
		RE::NiTransform inItem;            // the model in the sheet's space, now
		RE::NiTransform inItemFlat;        // ... and unfolded
		float           halfWidth{ 8.4f };
		float           halfHeight{ 11.1f };
		float           unfolded{ 1.0f };
		float           leftHolds{ 0.0f };
		float           rightHolds{ 1.0f };
		float           wide{ -1.0f };     // it lies on its side: PaperSheet::Hands
		float           strength{ 1.0f };  // 0: stiff
		float           bent{ 1.0f };      // how much of its bend shows
		// more than one sheet: the free hand has this one, there (the sheet's space)
		float           freeHolds{ 0.0f };
		RE::NiPoint3    freeAt;
		// ... it lies on another one (its model) and bends with it, so much; where it lies in that one's space
		const RE::NiAVObject* on{ nullptr };
		float                 withIt{ 0.0f };
		RE::NiTransform       place;
		float                 side{ 0.0f };  // 1: it is on that one's front, -1: on its back (less: not so firmly); neither goes through the other
		float                 apart{ 0.0f };  // ... and stays so far off it
	};

	// a_unfold sets the model's own bones to the unfolded letter (called once per model, then they are put back)
	void Pose(const Held& a_held, RE::NiNode* a_parent, float a_delta, const std::function<void()>& a_unfold);

	// Its two sides both show a page the right way round (the game's letters have the back's picture mirrored): the sheet is
	// simply turned over. False: a letter that stays stiff, only its front can have text.
	bool BothSides();

	// the letter's models are given up: their shapes get their own skin back
	void Drop();
	// once a frame: what was given up is freed once no frame draws it any more
	void Tick();
}
