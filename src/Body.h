#pragma once

#include "AnimClips.h"

// The pose of the player's body while reading, put on after the game animated and updated the skeleton each frame: a clip's
// pose, the head turned to the item, both arms solved so that the hands are where they hold it.
namespace Body
{
	enum Side : int
	{
		kLeft = 0,
		kRight = 1
	};

	struct HandGoal
	{
		RE::NiPoint3  palm;      // world point the palm center should touch
		RE::NiMatrix3 rotation;  // world rotation of the hand bone (+Z fingers, -Y palm normal)
		float         weight{ 0.0f };
	};

	struct Goals
	{
		std::optional<RE::NiPoint3> lookAt;
		float                       lookWeight{ 0.0f };
		std::array<HandGoal, 2>     hands;
	};

	// finds the bones of the player's 3rd person skeleton; false if the arms aren't there
	bool Setup(RE::Actor* a_player);
	// puts every bone and skin pointer back the way the game left them
	void Release();
	bool Ready();
	// set up on this 3D root
	bool Uses(RE::NiAVObject* a_root);

	// once per frame before Apply: takes back our rotations the animation didn't replace, sets the clip's pose by the weights
	// (0 = what the game's animation plays)
	void BeginFrame(const AnimClips::Pose& a_pose, const AnimClips::Legs& a_legs, float a_weight, float a_legsWeight);
	void Apply(const Goals& a_goals);
	// Later in the frame: puts back what we wrote if something animated those bones again after Apply (another
	// mod updating the player's animation after us). Returns how many bones were put back.
	int Reassert();

	// the skinned meshes on the body aren't the ones Setup saw (armor put on, taken off or reloaded): set up again
	bool MeshesChanged();

	// the bone a mesh's skin follows, those it names no node for too (nullptr: not known)
	RE::NiAVObject* SkinBone(const RE::NiSkinInstance* a_skin, std::uint32_t a_index);

	// the hand bone as it is now (after BeginFrame: in the clip's pose)
	RE::NiTransform HandWorld(Side a_side);
	// how deep the hand is in the thighs as the game has them (0: it isn't), and the hand laid on its own thigh instead
	float    InThigh(Side a_side);
	HandGoal OnThigh(Side a_side);
	// how big the hand is on this body, against the one the clips were made for (the female skeleton's: 0.85)
	float HandSize(Side a_side);
}
