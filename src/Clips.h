#pragma once

#include "BodyMath.h"
#include "Skeleton.h"

// The reading animations as read from the files (AnimFiles.h; made in Blender with tools/blender): poses of
// the body with the item laid in the hands, frame by frame, and the opening / page animations of the Book Menu's own models.
namespace Clips
{
	// the lower body: local rotations (parent space), the first one's (NPC COM) local position too
	inline constexpr int  kLegCount = 10;
	inline constexpr auto kLegs = std::span(Skeleton::kBody).subspan<1, kLegCount>();
	// the bones, parents before children: spine, neck, head (rotation relative to the 3D root), then the left and the right
	// arm (relative to NPC Spine2)
	inline constexpr int  kBoneCount = 47;
	inline constexpr auto kBones = std::span(Skeleton::kBody).subspan<1 + kLegCount, kBoneCount>();
	inline constexpr int  kChest = 2;
	inline constexpr int  kLeftArm = 5;    // from here on
	inline constexpr int  kRightArm = 26;  // ... to the end
	inline constexpr int  kLeftHand = 10;  // (its 15 finger bones follow it)
	inline constexpr int  kRightHand = 31;
	static_assert(std::size(Skeleton::kBody) == 1 + kLegCount + kBoneCount);

	// -1 spine / neck / head, 0 left arm, 1 right arm
	constexpr int Side(int a_bone) { return a_bone < kLeftArm ? -1 : a_bone < kRightArm ? 0 : 1; }

	// The item and the hands on it. The item's space: x right, y up the page, z to the reader, in body units (a book's origin
	// is its model's, a letter's the middle of the sheet).
	struct Hand
	{
		RE::NiPoint3 wrist;  // the hand bone in the item's space
		M::Quat      rotate;
		RE::NiPoint3 grip;            // where the fingertips are
		float        holds{ 0.0f };   // how much the hand belongs to the item (0: it goes its own way)
		float        behind{ 0.0f };  // how much the fingers are behind the book (its thickness matters to them)
	};

	struct Frame
	{
		std::array<M::Quat, kBoneCount> bones;
		std::array<M::Quat, kLegCount>  legs;
		RE::NiPoint3                    hips;
		std::array<Hand, 2>             hands;           // left, right
		float                           opened{ 0.0f };  // the grip: a closed book's .. an open one's
		float                           time{ 0.0f };    // the book's own animation at that moment (seconds: opens, closes, the page)
		float                           cover{ 0.0f };   // the front cover: closed .. open
		bool                            shown{ true };   // the item is in the hand (else in the pocket)
	};

	inline constexpr float kFps = 30.0f;

	struct Clip
	{
		std::vector<Frame> frames;
		float              duration{ 0.0f };
		float              turnAt{ -1.0f };  // a letter: edge-on to the eyes; a page: the fingers have it (-1: neither)
		float              takeAt{ -1.0f };  // a letter of more sheets: the free hand has one from here ..
		float              letAt{ -1.0f };   // .. to here (in the way back it's the other way round: seconds from its end)
	};
	inline Clip bookOut, bookOpen, bookRead, bookNext, bookPrev, bookClose, bookIn;
	inline Clip tomeFloat;  // a spell tome: the hands let it go, it hangs in the air
	inline Clip noteOut, noteRead, noteFlip, noteBack, noteUnflip, noteIn;
	// a letter of more sheets, read from its front, from its back: the free hand draws the front one off and puts it behind; the
	// same way back. (No frames: the files aren't there; it's read as one sheet then.)
	inline Clip noteNext, notePrev, noteNextBack, notePrevBack;
	// a map of the lakes: a wide sheet in both hands. (No frames: the files aren't there; it's held like a letter then.)
	inline Clip mapOut, mapRead, mapIn;
	// a light spell for what is read: the free hand (a book's and a map's right one) passes over it. (No frames: the file isn't there; no
	// light for that then.)
	inline Clip bookLight, noteLight, noteLightBack, mapLight;

	// the item's middle while it's read (feet, facing +y): where the camera looks
	inline constexpr RE::NiPoint3 kBookLook{ -3.0f, 28.5f, 96.9f };
	inline constexpr RE::NiPoint3 kNoteLook{ 1.8f, 27.0f, 101.0f };
	inline constexpr RE::NiPoint3 kMapLook{ 0.0f, 26.5f, 100.0f };
	// the book's size and the letter's half size the clips were fitted to
	inline constexpr float kFitBookScale = 0.96448f;
	inline constexpr float kFitBookBack = -1.6f;  // the back of the right cover (book space)
	inline constexpr float kFitNoteHalf[2] = { 8.4f, 11.1f };
	inline constexpr float kFitMapHalf[2] = { 11.1f, 8.4f };
	inline constexpr float kFitMapUp = 1.6f;  // the hands on a map: so much further from its corners than on a letter

	// a hand on a thinner (journals) / thicker (Black Books...) book, against the ordinary one: the wrist's shift and turn
	// (rotation vector) in the item's space, the finger bones' turns in the hand's
	struct Grip
	{
		RE::NiPoint3                 shift;
		RE::NiPoint3                 turn;
		std::array<RE::NiPoint3, 15> fingers;
	};
	struct Grips
	{
		Grip rightOpen;
		Grip rightClosed;
		Grip leftOpen;
	};
	inline constexpr float kThinBack = -0.6f;
	inline constexpr float kThickBack = -3.6f;
	inline Grips           thinBook, thickBook;

	// the Book Menu's own models: every vanilla book has book01's bones and animations, every letter note01's
	// (meshes\clutter\books\book01, note01): the bones' local position and rotation
	struct Track
	{
		struct Place
		{
			RE::NiPoint3 at;
			M::Quat      rotate;
		};
		std::span<const Skeleton::Bone> bones;
		std::vector<Place>              places;  // frames x bones
		int                             frames{ 0 };
		float                           duration{ 1.0f };
	};
	inline constexpr int              kMostTrackBones = static_cast<int>(std::size(Skeleton::kBook));
	inline constexpr const char*      kLeafTip = "Book TurnPage10";  // the turning page's last bone
	inline constexpr std::string_view kLeafBones = "Book TurnPage";  // ... all of them start like this
	inline Track                      bookOpens, bookCloses, pageForward, pageBack, noteOpens;
	// the letter unfolding with the half the hand holds kept in place (one bone, applied to the model)
	inline Track noteHeld;
}
