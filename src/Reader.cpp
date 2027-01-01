#include "Reader.h"

#include "AnimClips.h"
#include "AnimFiles.h"
#include "Arms.h"
#include "Body.h"
#include "BookEvents.h"
#include "BookLight.h"
#include "Camera.h"
#include "EasyText.h"
#include "Falling.h"
#include "FieldOfView.h"
#include "Fingers.h"
#include "Hints.h"
#include "Hook.h"
#include "HudMode.h"
#include "Idles.h"
#include "ImprovedCamera.h"
#include "Keys.h"
#include "MathUtil.h"
#include "Mesh.h"
#include "OtherTexts.h"
#include "Overlays.h"
#include "PageGlint.h"
#include "Pages.h"
#include "Paper.h"
#include "ReadEvent.h"
#include "ScholarsHabit.h"
#include "Settings.h"
#include "SkinNodes.h"
#include "SpellLearning.h"
#include "SpellTutor.h"
#include "Tags.h"
#include "Tome.h"

#include <Windows.h>

namespace Reader
{
	using namespace MathUtil;
	using Mesh::Half;
	using Flag = RE::UserEvents::USER_EVENT_FLAG;

	namespace
	{
		enum class Kind
		{
			kBook,
			kNote  // notes, letters, treasure maps
		};

		enum class Phase
		{
			kNone,
			kWaitInventory,  // opened from the inventory: waiting for it to close, and for the menu's camera to go back
			kSheathe,        // the weapons go away first
			kBring,          // the item is taken out (an item in the world: comes up into the hands)
			kClosed,         // a book is in the hands, closed: the player opens it
			kOpen,           // the book opens in the hands
			kReading,
			kClose,          // the book closes in the hands
			kStow,           // the item goes back into the pocket (or back where it lay)
			kFloat,          // a spell tome: out of the hands, it hangs in the air and falls apart
			kRelease         // the body goes back into the game's animation, the camera to its place
		};

		// seconds at animation speed 1
		constexpr float kBringTime = 0.9f;  // (from the world)
		constexpr float kStowTime = 0.85f;  // (back to the world)
		constexpr float kDropTime = 0.45f;

		// the letter tilted in the hand by the mouse or the right stick
		constexpr float kTiltMost = 0.32f;        // to the sides (radians: 18 degrees)
		constexpr float kTiltMostUp = 0.2f;       // up and down
		constexpr float kTiltMouse = 0.0016f;     // for each step of the mouse
		constexpr float kTiltBack = 0.9f;         // the hand comes back (a second)
		constexpr float kTiltFollow = 11.0f;      // ... and follows

		constexpr float kSheatheWait = 3.0f;
		constexpr float kInventoryWait = 3.0f;
		constexpr float kCameraBack = 2.0f;  // the menu's camera has so long to go back
		constexpr float kDropCameraTime = 0.75f;
		constexpr float kCoverShut = 0.12f;  // a book to be dropped is closed so far: the hands let it go
		constexpr float kRateCloseDrop = 1.55f;
		// How it leaves the hands (units a second): forward, up. Put away standing, the arm comes down with it first and lets it
		// go beside the hip, where it lies nearly flat: it lands before the feet.
		constexpr float kLetGoSpeed[]{ 25.0f, -30.0f };
		constexpr float kKnockedSpeed[]{ 70.0f, 20.0f };
		constexpr float kLetGoAt = 0.55f;      // the arm so far down (State::bodyWeight)
		constexpr float kOneHandFrom = 0.8f;   // from here on only one hand has it
		constexpr float kLoweredSpeed = 120.0f;
		constexpr float kLandsAhead[]{ 30.0f, 34.0f };  // where it lands from the feet (body units)
		constexpr float kLandsAside[]{ -6.0f, 14.0f };
		constexpr float kAimSpeed = 40.0f;     // at most, to get there
		constexpr float kFeetSpeed = 90.0f;    // walking, it goes along this fast at most (running, it flew far ahead)
		constexpr float kFlatSpeed = 4.0f;     // it turns flat as it falls (radians a second at most)
		// falling, it closes or folds, takes the real one's size, and the real one takes its place (seconds: at least, at most)
		constexpr float kHandOver = 0.2f;
		constexpr float kHandOverLatest = 0.45f;

		// the camera (body units; degrees across a 16:9 screen)
		struct View
		{
			NiPoint3 from;      // from the eyes: right, forward, up
			float    aimRight;  // where it looks: from the item in the hands
			float    aimUp;
			float    fov;
		};
		constexpr View  kBookView{ { 90.0f, -50.0f, 95.0f }, 3.0f, 8.0f, 20.0f };
		constexpr View  kNoteView{ { 114.0f, -91.0f, 110.0f }, -5.0f, 1.0f, 20.0f };
		constexpr View  kTomeView{ { 110.0f, -14.0f, 52.0f }, -5.0f, 8.0f, 38.0f };  // a spell tome: the reader's face and what rises are in it
		constexpr float kTomeViewTime = 2.2f;     // seconds
		constexpr float kCameraTime = 1.3f;       // seconds it takes to come in / go back
		constexpr float kCameraTimeEyes = 0.75f;   // ... to the eyes, from the game's 1st person
		constexpr float kShoulderTime = 1.5f;     // from one shoulder to the other, round the back
		constexpr float kShoulderLift = 30.0f;    // ... higher there: over the head, and no closer to the item
		constexpr float kViewSwitchTime = 1.1f;   // from over the shoulder to the eyes and back
		constexpr float kTurnBackTime = 0.8f;     // read in 1st person: the eyes turn back to where you look yourself
		constexpr float kHandOverTime = 0.3f;     // ... and what is left of the way to the game's own camera
		constexpr float kHandOverDropTime = 0.55f;
		constexpr float kEyesAbove = 2.0f;        // through the eyes: the item so far below the middle
		constexpr float kEyesFov = 68.0f;         // (the item as large as 90 degrees show it from the body's own eyes)
		// (these are for the right shoulder, the left one has them mirrored)
		// To the eyes from above the forehead, not through the head (a curve by these, from the eyes): the calmest way there is
		// with the item in view and the head out of the picture before it isn't drawn
		constexpr NiPoint3 kRoundFirst{ -3.0f, -16.0f, 74.0f };
		constexpr NiPoint3 kRoundLast{ 7.5f, 16.0f, 22.0f };
		constexpr float kHeadHidden = 20.0f;      // the head isn't drawn with the camera this close to its middle
		constexpr float kHeadShown = 21.5f;
		constexpr NiPoint3 kHeadMiddle{ 0.0f, 2.5f, 3.5f };  // from the head bone

		// 1st person is our camera at the eyes of the 3rd person body, of which only the arms are drawn (Arms.h). Where they end
		// must stay out of the picture: the eyes are a little in front of the head, wherever it turns, and the picture's lower
		// edge never goes further down than this (degrees below the horizon). Measured with 218 armors in all the reading
		// animations: the body leans over while something comes out of the pocket or goes back, the
		// eyes look ahead then.
		// The view is from above the body's own eyes: the hand that turns a page comes up to 12 from those, and the game draws nothing
		// closer than 15. From here even the thickest gauntlets stay further away (164 of them measured).
		constexpr NiPoint3 kEyesFromHead{ 0.0f, 5.5f, 14.2f };  // from the head bone, the body's own axes
		constexpr float    kEyesRaise = 0.15f;     // the camera height setting: this much of it at the eyes
		constexpr float    kEyesLower = 0.08f;     // (lower, and gauntlets come closer than 15)
		constexpr float    kLowestReading = 75.0f;
		constexpr float    kLowestPocket = 50.0f;
		constexpr float    kLowestSoft = 1.2f;     // it slows down softly before that
		constexpr float    kLowestSoftPocket = 6.0f;
		constexpr float    kLookUpTime = 0.6f;     // you looked further down than that before: the arms aren't drawn until their ends are out of sight
		constexpr float    kLookBackTime = 0.5f;   // ... nor afterwards, once the arms are down
		constexpr float    kArmsDown = 0.5f;
		constexpr float    kArmsOnly = 0.97f;      // so close to the eyes (the view) only the arms are drawn
		constexpr float    kLookDownTime = 0.5f;   // from looking ahead to the item in the hands
		constexpr float kGoBackLatest = 1.2f;
		constexpr float kGoBackView = 0.7f;       // ... from the eyes: once it's on its way to the shoulder

		// The body plays the reading clips (AnimClips), the item lies where their hands have it. How fast each
		// one plays (times the animation speed)
		constexpr float kRateFlipAway = 1.5f;  // a letter turned back before it's put away
		constexpr float kClipCross = 0.2f;  // seconds one clip blends into the next
		constexpr float kGripTime = 1.0f;   // seconds a letter takes from one hand to the other
		constexpr float kBodyIn = 0.35f;    // seconds the body blends into the clips ...
		constexpr float kBodyOut = 0.4f;    // ... and back into the game's animation
		constexpr float kLegsBack = 0.2f;   // the legs are the game's again when you walk off

		// clip times
		constexpr float kNoteOutShown = 14.0f / 30.0f;  // the letter is out of the pocket: it rustles
		constexpr float kUnfoldFrom = 19.0f / 30.0f;    // ... it unfolds
		constexpr float kUnfoldTime = 17.0f / 30.0f;
		constexpr float kFoldTime = 11.0f / 30.0f;   // the put away clip: folded again
		constexpr float kMapUnfoldFrom = 20.0f / 30.0f;  // the maps' clips: the same
		constexpr float kMapFoldFrom = 5.0f / 30.0f;     // (the left hand lets go first)
		constexpr float kMapFoldTime = 12.0f / 30.0f;
		constexpr float kCoverMoves = 0.6f;          // the book opening: its sound
		constexpr float kLeafTime = 0.93f;           // a page: how long it turns, from the clip's turnAt on
		constexpr float kPageAgainFrom = 0.3f;       // the next page right after one: the clip starts this long before turnAt
		constexpr float kPicturesWait = 3.0f;        // the hand waits this long for the next pages to be drawn
		// a spell tome, open: its light shines so long, then the hands let it go. (Clip times:) it falls apart from here, so long
		constexpr float kTomeShines = 0.8f;
		constexpr float kTomeFallsFrom = 1.35f;
		constexpr float kTomeFalls = 2.0f;
		constexpr float kTomeBack = 3.9f;            // the camera is yours again, or the inventory opens
		// ... one that has to be studied (the mod Spell Tutor): so long, pages are turned and the time passes, until it is known what
		// came of it. Then what is seen of that, before the book is closed or falls apart
		constexpr float kStudyLeast = 3.4f;
		constexpr float kStudyEachHour = 2.2f;
		constexpr float kStudyMost = 7.0f;
		constexpr float kStudyLeafRest = 0.35f;  // between two pages
		constexpr float kLessonSeen = 1.3f;
		constexpr float kLightDies = 0.9f;
		constexpr float kLightLeast = 0.35f;     // learned bit by bit: nothing of it yet
		constexpr float kHurry = 2.2f;               // closed while a page turns: it falls this much faster

		// The camera goes a little with the mouse or the right stick while you read: at the eyes it turns, over the shoulder it
		// goes round the item (degrees, all the way to one side)
		constexpr float kLookSide = 9.0f;
		constexpr float kLookUp = 5.0f;
		constexpr float kRoundSide = 11.0f;  // over the right shoulder to the left more, to the right less: there the head comes in front of the item
		constexpr float kRoundLess = 3.0f;
		constexpr float kRoundUp = 6.0f;
		constexpr float kLookMouse = 1.0f / 280.0f;  // of the way, for each step of the mouse
		constexpr float kLookFollow = 9.0f;
		constexpr float kLookBack = 3.0f;      // the stick is let go: back to the middle (a second)
		constexpr float kLookTurning = 0.4f;   // ... of it is left while a letter is turned over: the arms' ends are closest then
		// what the picture's lower edge may see then (see kLowestReading), and less of it for each degree to the side
		constexpr float kLookLowest = 79.0f;
		constexpr float kLookLowestSide = 0.4f;
		constexpr float kLookLowestSoft = 0.8f;

		// zoom: the field of view gets smaller, the view goes to the middle of the item, the mouse or the stick moves it over it
		constexpr float kZoomMost = 3.5f;
		constexpr float kZoomNotch = 1.18f;    // the wheel, a notch
		constexpr float kZoomHeld = 1.3f;      // the triggers, a second (as a power of e)
		constexpr float kZoomFollow = 9.0f;
		constexpr float kZoomedIn = 1.05f;     // from here on the mouse moves the view, it doesn't tilt the letter
		constexpr float kPanMouse = 1.3f / 1080.0f;  // of the height seen, for each step of the mouse
		constexpr float kPanStick = 0.9f;            // ... a second

		constexpr float kHitWait = 0.3f;        // a reported hit waits this long for the health to go down (seconds)
		constexpr float kLookWeight = 0.5f;     // the head turns this much more to the item than the clip has it
		constexpr int   kEmptySpreads = 8;       // a book without any text: this many blank spreads to turn through
		constexpr float kForcedWait = 0.25f;      // "always in 1st person" from 3rd person: over the shoulder first, then to the eyes
		constexpr float kForcedCamera = 1.0f;     // ... the camera comes in
		constexpr float kForcedView = 1.35f;      // ... and goes on to the eyes: the head is passed at the side
		constexpr float kThirdWait = 0.6f;        // the game camera asked into 3rd person: how long it may take
		constexpr float kThirdAgain = 0.15f;      // ... asked again meanwhile
		const NiPoint3  kPalm{ 0.0f, -1.4f, 4.4f };  // the palm's middle in hand bone space
		constexpr float kPaperStrength = 1.0f;       // PaperSheet's: 1 = a sheet that hangs and swings a lot
		constexpr float kSheetMiddle = 0.1f;         // a letter's middle layer, in front of its model's plane

		constexpr NiPoint3 kStandingEyes{ 0.0f, 3.0f, 125.5f };  // the eyes of a body that stands upright (body frame): the camera's place is from them
		constexpr NiPoint3 kReadingEyes{ 0.0f, 8.0f, 127.0f };   // ... of the body as it reads
		constexpr NiPoint3 kHipsStanding{ 0.0f, 0.0f, 68.9f };   // the hips of the reading animations
		constexpr float    kHipsSitting = 50.0f;                 // lower than this: sitting on the ground

		// every vanilla book model: spine at x -9.28, pages 18.23 wide (model space)
		constexpr float       kBookSpine = -9.28f;
		constexpr float       kBookPage = 18.23f;
		constexpr const char* kCoverBone = "Book Front2";
		constexpr const char* kLetterModel = "Clutter\\Books\\Note01\\Note01.nif";
		// A journal's strap: its bones, and how far (degrees about their z) from closed over the front cover to folded back behind the
		// book, where our animations have it (tools/blender/common.py)
		constexpr std::pair<const char*, float> kStrap[]{ { "Book Flap1", 192.0f }, { "Book Flap2", 115.0f }, { "Book Flap3", 52.0f } };

		// a letter of more than two pages: the sheet behind the one that is read lies turned about the hand that holds them (degrees),
		// so far behind
		constexpr float    kSheetTurn = 2.2f;
		constexpr float    kSheetGap = 0.3f;
		constexpr float    kSheetEdge = 0.25f;  // (how much they face the reader when that gap closes, see Behind)
		constexpr float    kSheetRelief = 0.25f;  // ... and more while they slide: the paper isn't even (its dents don't fit each other then)
		constexpr NiPoint3 kSheetHeld{ 6.0f, -7.0f, 0.0f };
		constexpr float    kSheetsMeet = 0.8f;            // falling they become the one the world has (not quite: they would flicker)
		constexpr float    kSheetSettles = 7.0f / 30.0f;  // let go sticking out a little: it lies in its place so much later
		constexpr float    kSheetPasses = 28.5f / 30.0f;  // (from the clip's start) beside the other one the drawn sheet goes from its front to its back
		constexpr float    kSheetPassing = 0.07f;
		constexpr float    kSheetGrip = 4.0f / 30.0f;     // from one hand to the other
		constexpr float    kSheetCalm = 0.25f;            // back with the others it bends as they do, after so many seconds

		using OpenBook_t = void(const RE::BSString&, const RE::ExtraDataList*, RE::TESObjectREFR*, RE::TESObjectBOOK*, const RE::NiPoint3&,
			const RE::NiMatrix3&, float, bool);

		OpenBook_t*       openBook{ nullptr };
		using ReadBook_t = bool(RE::TESObjectBOOK*, RE::TESObjectREFR*);
		ReadBook_t*       readBook{ nullptr };
		using SpecialIdles_t = void(RE::AIProcess*, RE::Actor*);
		SpecialIdles_t*   specialIdles{ nullptr };
		using AddMessage_t = void(RE::UIMessageQueue*, const RE::BSFixedString&, RE::UI_MESSAGE_TYPE, RE::IUIMessageData*);
		AddMessage_t*     addMessage{ nullptr };
		std::atomic<bool> bookMenuHidden{ false };  // another mod sent the Book Menu away while something is read
		thread_local bool ownMessage{ false };
		thread_local bool holdBookMenu{ false };  // the game's opener runs for us: all it does but opening its menu
		bool              skeletonHook{ false };  // posed from the player's skeleton update (else from the camera update)

		struct Pending
		{
			std::string         description;
			RE::ExtraDataList*  extra{ nullptr };
			RE::ObjectRefHandle ref;
			RE::TESObjectBOOK*  book{ nullptr };
			NiPoint3            pos;
			NiMatrix3           rot;
			float               scale{ 1.0f };
			bool                useDefaultPos{ true };
			std::optional<std::string> written;  // the text another mod wrote for it (the description only says whose it is)

			const std::string& Text() const { return written ? *written : description; }
		};

		// where things are on the model (model space, unscaled)
		struct Metrics
		{
			float spineX{ 0.0f };   // books: the spine
			float pageW{ 18.0f };   // books: one page's width; notes: the sheet's
			float pageH{ 22.0f };
			bool  wide{ false };    // a map of the lakes: the letter's sheet on its side, both hands have it (pageW, pageH: as it is held)
			float centerX{ 0.0f };  // notes: the sheet's middle
			float centerY{ 0.0f };
			float cover{ Clips::kFitBookBack };  // books: the back of the right cover (how thick the book is)
			bool  rigged{ false };  // it has the vanilla models' bones: our own opening and page animations fit it
			NiPoint3 restCenter;    // its middle and size (half across) as it is loaded: closed, folded
			float    restSize{ 0.0f };
		};

		struct State
		{
			Phase   phase{ Phase::kNone };
			Kind    kind{ Kind::kBook };
			Pending pending;
			float   clock{ 0.0f };  // seconds in this phase
			bool    fromInventory{ false };
			bool    fromWorld{ false };
			bool    carried{ false };
			bool    dropped{ false };

			RE::NiPointer<RE::NiAVObject> takeOut;  // the model in the hands (its rest pose: a closed book, a folded letter)
			// the shapes the pages are shown on: a book's left page, the turning one's front and back, the right one; a letter's
			struct PageShape
			{
				RE::NiPointer<RE::BSGeometry> geometry;
				int                           page{ INT_MIN };
			};
			std::array<PageShape, 4> shapes;  // (a letter's second sheet: the last two)
			int                      page{ 0 };  // a book's left page; a letter's
			int                      otherPage{ 1 };  // a letter's on its other side, away from the reader
			std::string                                  modelPath;
			RE::NiPointer<RE::NiSourceTexture>           picture;  // a fishing map's: it is shown instead of a page

			// A letter of more than two pages: another sheet behind the one that is read. The free hand draws the front one off and
			// puts it behind (or the other way round); with more sheets than two the one behind is always the next.
			RE::NiPointer<RE::NiAVObject> second;
			bool                          secondTried{ false };
			std::array<int, 2>            secondPages{ -1, -1 };  // to the reader, on its other side
			float                         secondWith{ 1.0f };     // it bends with the front one
			struct Change
			{
				int                                      dir{ 0 };
				int                                      to{ 0 };
				float                                    waited{ 0.0f };
				bool                                     ready{ false };
				std::array<AnimClips::Item::Hand, 2>     at;  // the free hand as it takes the sheet, as it lets it go
			};
			Change change;
			float  freeHolds{ 0.0f };  // how much the free hand is at the sheets

			// a light spell for what is read
			struct Light
			{
				const RE::SpellItem* spell{ nullptr };  // the one the player knows (none: there is no key for it)
				float                lookIn{ 0.0f };    // until that is asked again
				bool                 queued{ false };
				bool                 comes{ false };  // the hand brings it
				bool                 on{ false };
			};
			Light light;
			Metrics                                      metrics;

			struct SpellTome
			{
				RE::SpellItem* spell{ nullptr };  // (none: it is an ordinary book)
				bool           learned{ false };  // the book is gone, the spell is there
				bool           hurry{ false };
				float          wide{ 0.0f };      // the camera's way to kTomeView

				// it has to be studied
				enum class Lesson
				{
					kNone,     // the spell is learned as the book falls apart
					kStudied,
					kAsked,    // the game has used the tome up, the mod that teaches says what comes of it
					kLearned,  // ... the spell, and the tome is used up: it floats and falls apart
					kKept,     // ... the spell, and the tome is there again
					kPartly,   // ... some more of the spell
					kFailed,   // ... nothing
					kLeft,     // ... nothing was tried: it is put away again
					kLost      // ... nothing, and the tome is gone
				};
				Lesson lesson{ Lesson::kNone };
				bool   asksFirst{ false };  // Immersive Spell Learning: it asks over the open book, the study comes after that
				float  lessonTime{ 0.0f };  // seconds in it (at animation speed 1)
				float  studyTime{ 0.0f };
				float  hours{ 0.0f };   // of the game's time: all of it, what has passed
				float  passed{ 0.0f };
				float  leafIn{ 0.0f };  // until the next page is turned
				float  known{ -1.0f };  // learned bit by bit: how much is known, how much is seen of that
				float  knownSeen{ 0.0f };
			};
			SpellTome tome;
			bool                                         placed{ false };

			// an item from the world: where it lay; its own model is hidden while it's in the hands
			RE::NiPointer<RE::NiAVObject> worldModel;
			NiTransform                   worldPose;
			bool                          falls{ false };  // it can be dropped (else it goes back to where it lay)
			bool                          putBack{ false };  // ... but it goes back all the same when you are done (the setting)

			// Let go: what was in the hands is still the one drawn for the first moments of its fall, then the real one is.
			struct HandedOver
			{
				bool                          on{ false };
				RE::NiPointer<RE::NiAVObject> real;
				NiPoint3                      realCenter;  // the middle of the real one and of ours, each in its model's space
				NiPoint3                      center;
				float                         scale{ 1.0f };  // ours: from, to
				float                         scaleTo{ 1.0f };
				float                         open{ 0.0f };  // a letter unfolded, a book's closing animation: from, to
				float                         openTo{ 0.0f };
				std::array<float, 2>          holds{};
				float                         time{ 0.0f };
				int                           drawn{ 0 };  // frames in a row
			};
			HandedOver handed;
			bool       lowering{ false };  // the arm comes down with it, about to let it go

			NiPoint3 eyeLocal{ kStandingEyes };  // the eyes in the body frame (set at the start)
			NiPoint3 eyesPosed;  // the eyes of the body as it reads, in its 3D root (smoothed)
			NiPoint3 eyesSpeed;
			bool     eyesPosedKnown{ false };

			// sitting: the legs are the game's, the body reads from where the hips are
			bool     seated{ false };
			std::array<float, 2> rest{};  // how much a free hand rests on the thigh
			NiPoint3 seatShift;  // the hips, from where a standing reader has them (body frame)

			// dropped, taken or put away: the camera has let go of the item, while the hands still close it
			bool     leaving{ false };
			float    sinceLeft{ 0.0f };
			NiPoint3 eyesLeft;                // back into the game's 1st person: the eyes at that moment (body frame)
			float    lookPitch{ 0.0f };       // ... and how far down you look
			std::optional<float> gamePitch;   // ... the game's own camera, a frame ago

			float view{ 0.0f };  // 0 = over the shoulder, 1 = at the eyes (eased)
			Glide viewMove;
			Glide shoulder;  // 1 = the camera is over the right shoulder, -1 = the left one
			Glide turnBack;      // 1: the eyes look where the game's 1st person does
			NiPoint3 firstEyes;  // the game's 1st person camera at the start (body frame)
			Glide lookUp;        // 1: the eyes don't look further down than kLowest...
			float lookDown{ 0.0f };           // how much they are on the item (else ahead)
			bool  bodyAway{ false };          // the body isn't drawn (1st person)
			bool  culledInFirst{ false };     // ... how the game has it in its own 1st person
			// the camera's places, how far from the item: over the shoulder, at the eyes (for the field of view)
			float overDistance{ 0.0f };
			float eyesDistance{ 0.0f };
			float cameraLift{ 0.0f };  // the camera height setting, smoothed (units)
			bool  cameraLiftKnown{ false };

			bool  flipped{ false };  // the letter is turned over (its other side to the reader)

			// ---- the reading clips

			struct ClipPlay
			{
				const Clips::Clip* clip{ nullptr };
				float              time{ 0.0f };
				float              rate{ 1.0f };
			};
			struct Posed
			{
				AnimClips::Pose pose{};
				AnimClips::Legs legs{};
				AnimClips::Item item{};
			};
			ClipPlay clipNow;
			ClipPlay clipFrom;           // blending out (no clip: the still pose below)
			float    clipCross{ 1.0f };
			Posed    still;
			Posed    now;                // this frame's pose, blended
			Posed    fitted;             // ... with the grips for this book's thickness, breathing (what the body gets)
			float    clipStop{ -1.0f };  // the clip waits at this time (-1: it doesn't)
			float    bookTime{ 0.0f };   // the book's own animation (AnimClips::Item::time of the clip playing)
			float    bodyWeight{ 0.0f };   // how much the body is in the pose (else the game's animation)
			float    legsWeight{ 1.0f };
			float    openWeight{ 0.0f };  // the held offsets and the look come in when it's up for reading
			float    breath{ 0.0f };      // seconds
			NiPoint3 lastFeet;
			bool     lastFeetKnown{ false };
			NiPoint3 feetSpeed;
			NiPoint3 itemPoint;  // the item's middle (world), as last placed
			float    paperTime{ 0.0f };  // passed since the letter's paper was last moved
			struct Tilt
			{
				float want{ 0.0f };
				float now{ 0.0f };
				float speed{ 0.0f };
			};
			Tilt  tiltSide;  // the letter tilted in the hand (radians): its face to the right, its top away
			Tilt  tiltUp;
			float tiltWeight{ 0.0f };
			Tilt  lookSide;  // the camera's way with the mouse: -1..1, to the right, up
			Tilt  lookUpward;
			float lookWeight{ 0.0f };
			float lookTurning{ 1.0f };
			bool  lookByStick{ false };

			// a book's page turned by the hand
			enum class Leaf
			{
				kBook,    // lies as the book's own animation has it
				kStill,   // stays where the hand put it
				kTurning  // follows the hand
			};
			struct PageTurn
			{
				int   dir{ 0 };     // +1 next, -1 back (0: none)
				int   queued{ 0 };  // the key pressed once more meanwhile
				int   from{ 0 };    // the left page before and after
				int   to{ 0 };
				float waited{ 0.0f };
				Leaf  leaf{ Leaf::kBook };
				int   leafDir{ 1 };
				bool  show{ false };     // the next pose: the page starts to turn
				float leafTime{ 1.0f };  // the page's own animation
				bool  leafOver{ true };
			};
			PageTurn turn;
			std::array<RE::NiTransform, Clips::kMostTrackBones> leafShown{};  // the turning page's bones as last shown (bookOpens' order)
			// a letter turned over by both hands
			struct Over
			{
				int   dir{ 0 };
				int   to{ 0 };         // the page on its other side (-1: blank)
				float waited{ 0.0f };
				bool  ready{ false };
				bool  done{ false };   // past edge-on: the other side is shown
			};
			Over  over;
			bool  backShown{ false };   // the sheet's back is to the reader
			bool  leftHand{ false };    // the letter is in the left hand, or on its way there
			bool  wideMap{ false };     // see Metrics::wide
			float gripTime{ 1.0f };     // 1: it is there
			// the fingers behind the letter, fitted to the gloves worn: for each hand
			struct FittedHand
			{
				Fingers::Turns turns;
				NiPoint3       wrist;  // ... where it is on the letter then
			};
			std::optional<std::array<FittedHand, 2>> fingers;
			std::optional<NiPoint3>                  leftArm;  // an open book: the left hand goes this way for the sleeve, the glove (item space)
			float sheetSide{ 1.0f };    // how much the shown side faces the camera (cosine)
			float openTime{ 0.0f };       // the book's opening animation
			bool  closedOnce{ false };
			bool  closeAsked{ false };  // ... as soon as the page lies
			bool  sounded{ false };     // this phase's sound was played

			struct Zoom
			{
				float want{ 1.0f };
				float now{ 1.0f };
				float panX{ 0.0f };  // of what the view may move over the item: to the right, up (body units)
				float panY{ 0.0f };
				float panXNow{ 0.0f };
				float panYNow{ 0.0f };
				float seen{ 30.0f };  // the height seen at the item (world units)
			};
			Zoom zoom;
			// bones looked up once per model
			struct TrackBones
			{
				const RE::NiAVObject*                               model{ nullptr };
				const Clips::Track*                                 track{ nullptr };
				std::array<RE::NiAVObject*, Clips::kMostTrackBones> bones{};
			};
			std::vector<TrackBones> trackBones;
			RE::NiPointer<RE::NiAVObject> skeleton;  // ... and the head and the hips of the body
			RE::NiPointer<RE::NiAVObject> head;
			RE::NiPointer<RE::NiAVObject> hips;

			// the eyes' view: the 3rd person camera in front of the eyes (the head hidden), instead of the game's 1st person
			bool     eyeWanted{ false };
			NiPoint3 eyeAim;  // where the eyes' view looks (the held item, smoothed)
			NiPoint3 eyeAimSpeed;
			bool     eyeAimKnown{ false };
			float    eyesIn{ -1.0f };        // until the camera goes on to the eyes by itself
			bool     startedFirst{ false };  // the game was in 1st person: it goes back to it afterwards
			float    thirdCheck{ -1.0f };    // waiting for the game camera to go to 3rd person
			int      thirdAsked{ 0 };
			bool     gameFirst{ false };     // it stays in 1st person: our camera and the body are shown from there
			bool     bodyInFirst{ false };   // (what was changed for that, to be put back)
			bool     bodyWasCulled{ false };
			bool     bodyWasHidden{ false };
			bool     armsWereCulled{ false };
			bool     headHidden{ false };
			std::vector<RE::NiPointer<RE::NiAVObject>> hiddenHead;  // the face, hair, helmet... not drawn meanwhile
			float                                      headChecked{ 0.0f };

			int  textLetters{ -1 };
			bool                 readTold{ false };  // the game's scripts heard that it is read
			bool                 scripted{ false };  // lying in the world: a quest or a script may take it while it is read
			std::uint64_t        readFrom{ 0 };
			ReadEvent::Listeners listeners;
			std::optional<Pages::Book> toSet;  // its text, for the page setter

			std::vector<Flag> disabledControls;
			std::vector<RE::PlayerInputHandler*> heldHandlers;  // the feet: what was switched off
			RE::PlayerInputHandler* heldActivate{ nullptr };
			bool                                 feetHeld{ false };
			bool              vanityOff{ false };  // the game's own camera ride when nothing is pressed for long
			bool              hudHidden{ false };
			float             cameraWait{ 0.0f };   // since the menus closed (see PassingCamera)
			std::vector<const RE::IMenu*> menusBefore;  // open since before the reading, and it didn't matter: another mod's own display
			bool              menuOver{ false };    // a menu that needs the keys is open over the reading: they are its
			float             feetWatch{ 0.0f };    // seconds they have been walking though they are held; below 0: seen to
			bool              posed{ false };
			float             hintsIn{ 0.0f };  // seconds until the key hints are looked at again

			// hits while reading: the health of the last frames, and how long a reported hit still waits for it to go down
			struct Hurt
			{
				std::array<float, 12> recent{};
				std::size_t           next{ 0 };
				float                 wait{ 0.0f };
			};
			Hurt hurt;
		};

		State             state;
		enum HitKind
		{
			kNoHit,
			kTouched,  // counts if it takes health
			kStruck    // by a weapon, an arrow, a fist or claws
		};
		std::atomic<int>  hitRequested{ kNoHit };
		std::atomic<bool> switchRequested{ false };
		std::atomic<bool> shoulderRequested{ false };
		float             frameDelta{ 0.016f };
		std::atomic<bool> animationsRequested{ false };
		std::atomic<bool> abortRequested{ false };
		std::atomic<int>  flipRequested{ 0 };   // letters: +1 / -1
		std::atomic<int>  pageRequested{ 0 };   // books: +1 / -1
		std::atomic<bool> openRequested{ false };  // a closed book
		std::atomic<bool> gripRequested{ false };  // a letter: the other hand
		std::atomic<bool> lightRequested{ false };  // the light spell: on, off
		std::atomic<int>  mouseX{ 0 };  // moved since the last frame
		std::atomic<int>  mouseY{ 0 };
		std::atomic<float> stickX{ 0.0f };  // the right stick as it is
		std::atomic<float> stickY{ 0.0f };

		std::atomic<std::uint64_t> moveWish{ 0 };  // when a movement key or the left stick was last seen down
		constexpr std::size_t      kModifyMovementData = 0x11A;  // (its place in PlayerCharacter's table; VR isn't supported)

		std::atomic<bool>  closeRequested{ false };
		std::atomic<bool>  takeRequested{ false };
		constexpr int      kCloseText = 1000;
		std::atomic<int>   textRequested{ -1 };  // Easy2Read's text: the device its key was pressed on
		bool               textPressed{ false };  // its key is down (input events only)
		std::atomic<int>   wheel{ 0 };            // notches turned (up: closer)
		std::array<std::atomic<float>, 2> triggers{};  // LT, RT
		std::atomic<bool>  gamepad{ false };      // the last key came from there
		bool               stickLetGo{ false };   // the left stick (input events only)
		std::uint64_t      stickSeen{ 0 };
		std::atomic<std::uint64_t> readHeard{ 0 };  // when the game last told its scripts that something is read, and what
		std::atomic<RE::FormID>    readHeardOf{ 0 };

		bool Active() { return state.phase != Phase::kNone; }

		// put away, an item from the world falls from the hands (else they put it back where it lay)
		bool FallsWhenDone() { return state.fromWorld && state.falls && !state.putBack; }

		// the letter has a page on each side (else its front is turned to the reader for every page)
		bool TwoSided() { return Paper::BothSides() && state.shapes[1].geometry; }

		// in the hands and held still: to be read or opened
		bool Held() { return state.phase == Phase::kReading || state.phase == Phase::kClosed; }

		// a spell tome in the air, before it is all gone
		bool Floating() { return state.phase == Phase::kFloat && !state.tome.learned; }

		using Lesson = State::SpellTome::Lesson;

		// nobody knows yet whether the spell is learned and whether there still is a tome
		bool Undecided() { return state.tome.lesson == Lesson::kAsked; }

		// open before the reader
		bool Up() { return state.phase == Phase::kOpen || Held() || Floating(); }

		// taken out and not on its way back yet
		bool Out() { return state.phase == Phase::kBring || state.phase == Phase::kOpen || Held(); }

		void ShowBodyInFirst(bool a_show);
		void HideBody(bool a_hide);
		void WholeBody();
		bool BackToFirstPerson();

		float Speed() { return std::clamp(Settings::One(&Settings::Values::animationSpeed), 0.3f, 3.0f); }

		RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

		RE::NiNode* Root(bool a_firstPerson)
		{
			const auto player = Player();
			const auto root = player ? player->Get3D(a_firstPerson) : nullptr;
			return root ? root->AsNode() : nullptr;
		}

		// the head and the hips of the 3rd person body, looked up again only when it is another one
		constexpr const char* kHeadBone = "NPC Head [Head]";

		RE::NiAVObject* BodyBone(const char* a_name, RE::NiPointer<RE::NiAVObject> State::* a_kept)
		{
			const auto root = Root(false);
			if (!root || !Active()) {
				return root ? root->GetObjectByName(a_name) : nullptr;
			}
			if (state.skeleton.get() != root) {
				state.skeleton.reset(root);
				state.head.reset(root->GetObjectByName(kHeadBone));
				state.hips.reset(root->GetObjectByName(Clips::kLegs[0].name));
			}
			return (state.*a_kept).get();
		}

		RE::NiAVObject* Head() { return BodyBone(kHeadBone, &State::head); }
		RE::NiAVObject* Hips() { return BodyBone(Clips::kLegs[0].name, &State::hips); }

		bool FirstPersonView()
		{
			const auto camera = RE::PlayerCamera::GetSingleton();
			return camera && camera->IsInFirstPerson();
		}

		bool MenuOpen(std::string_view a_name)
		{
			const auto ui = RE::UI::GetSingleton();
			return ui && ui->IsMenuOpen(a_name);
		}

		void QueueMenu(std::string_view a_name, RE::UI_MESSAGE_TYPE a_type)
		{
			if (const auto queue = RE::UIMessageQueue::GetSingleton()) {
				queue->AddMessage(a_name, a_type, nullptr);
			}
		}

		std::string KindName(Kind a_kind)
		{
			return a_kind == Kind::kNote ? "note" : "book";
		}

		std::string BookName(const RE::TESObjectBOOK* a_book)
		{
			const char* name = a_book ? a_book->GetName() : nullptr;
			return name && *name ? name : std::format("{:08X}", a_book ? a_book->GetFormID() : 0);
		}

		std::string Lower(std::string a_text)
		{
			std::ranges::transform(a_text, a_text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return a_text;
		}

		bool IsNote(RE::TESObjectBOOK* a_book)
		{
			if (a_book->IsNoteScroll()) {
				return true;
			}
			const auto art = a_book->inventoryModel;
			const char* model = art ? art->GetModel() : nullptr;
			const auto  path = Lower(model ? model : "");
			return path.find("note") != std::string::npos || path.find("fishmap") != std::string::npos;
		}

		// The Black Books are read in the game's own Book Menu: what comes out of them belongs to it.
		bool IsBlackBook(const RE::TESObjectBOOK* a_book)
		{
			const auto art = a_book->inventoryModel;
			for (const char* model : { art ? art->GetModel() : nullptr, a_book->GetModel() }) {
				if (model && Lower(model).find("blackbook") != std::string::npos) {
					return true;
				}
			}
			return false;
		}

		// ---- the HUD and the controls ----

		bool TypingElsewhere();
		bool CoveringMenuOpen();
		bool InputMenuOpen();
		void RememberMenus();
		bool CoveringMenu(const RE::BSFixedString& a_name);
		bool TakesKeys(const RE::IMenu& a_menu);
		bool ItemVisible();

		// What is always on the screen goes while something is read: the HUD but for what it has to tell (HudMode), other mods' own
		// displays that were there before, menus or not (Overlays). The switch for all menus at once (the console's "tm") is left
		// alone: messages went with it, other mods' too. What opens later is there to be seen.
		struct OtherUi
		{
			struct Faded
			{
				RE::GPtr<RE::GFxMovieView> view;
				double                     whole{ -1.0 };  // its own alpha (UI thread)
			};
			bool                                    hidden{ false };
			float                                   shown{ 1.0f };  // on the way there: 0 to 1
			std::vector<RE::GPtr<RE::GFxMovieView>> before;         // open since before the reading
			std::vector<std::shared_ptr<Faded>>     gone;
		};
		constexpr float kUiFadeOut = 0.35f;  // seconds
		constexpr float kUiFadeIn = 0.5f;
		OtherUi otherUi;

		void RememberWidgets()
		{
			otherUi.before.clear();
			Overlays::ForgetLayers();
			const auto ui = RE::UI::GetSingleton();
			if (!ui) {
				return;
			}
			std::string names;
			for (const auto& [name, entry] : ui->menuMap) {
				const auto menu = entry.menu.get();
				if (!menu || std::ranges::none_of(ui->menuStack, [&](const auto& a_open) { return a_open.get() == menu; })) {
					continue;
				}
				const std::string_view id{ name.c_str() };
				if (id == RE::HUDMenu::MENU_NAME || id == RE::FaderMenu::MENU_NAME || id == RE::CursorMenu::MENU_NAME || id == RE::Console::MENU_NAME ||
					id == RE::LoadingMenu::MENU_NAME || CoveringMenu(name) || Overlays::TellsSomething(id) || TakesKeys(*menu)) {
					continue;
				}
				const bool layer = Overlays::AddLayer(*menu);
				if (menu->uiMovie) {
					otherUi.before.push_back(menu->uiMovie);
				} else if (!layer) {
					continue;
				}
				names += std::format("{}{}", names.empty() ? "" : ", ", id);
			}
			logs::debug("The HUD shows only its messages while reading; hidden with it: {}", names.empty() ? "nothing" : names);
		}

		void ShowWidgets(float a_shown, bool a_again = false)
		{
			bool news = !a_again;
			if (a_shown < 1.0f) {
				for (const auto& view : otherUi.before) {
					if (!view->GetVisible()) {
						continue;
					}
					if (std::ranges::none_of(otherUi.gone, [&](const auto& a_gone) { return a_gone->view == view; })) {
						otherUi.gone.push_back(std::make_shared<OtherUi::Faded>(view));
						news = true;
					}
					if (a_shown <= 0.0f) {
						view->SetVisible(false);  // (here and now: STB Widgets shows its own again every frame, before this and behind the UI's tasks)
					}
				}
			}
			if (otherUi.gone.empty() || !news) {
				return;
			}
			SKSE::GetTaskInterface()->AddUITask([gone = otherUi.gone, a_shown] {
				constexpr auto kAlpha = "_root._alpha";
				for (const auto& widget : gone) {
					if (widget->whole < 0.0) {
						RE::GFxValue alpha;
						widget->whole = widget->view->GetVariable(&alpha, kAlpha) && alpha.IsNumber() ? alpha.GetNumber() : 100.0;
					}
					widget->view->SetVariable(kAlpha, widget->whole * static_cast<double>(a_shown), RE::GFxMovie::SetVarType::kNormal);
					widget->view->SetVisible(a_shown > 0.0f);
				}
			});
			if (a_shown >= 1.0f) {
				otherUi.gone.clear();
			}
		}

		void ShowOtherUi()
		{
			const float shown = Smooth(otherUi.shown);
			ShowWidgets(shown);
			HudMode::Set(otherUi.hidden, shown);
			Overlays::Set(shown);
		}

		// It fades (FadeHud); a_now: at once, for a menu that comes up or a game that is loaded.
		void HideHud(bool a_hide, bool a_now = false)
		{
			const float to = a_hide ? 0.0f : 1.0f;
			const bool  news = otherUi.hidden != a_hide || (a_now && otherUi.shown != to);
			otherUi.hidden = a_hide;
			if (a_now) {
				otherUi.shown = to;
			}
			if (news) {
				ShowOtherUi();
			}
		}

		void FadeHud(float a_delta)
		{
			const float to = otherUi.hidden ? 0.0f : 1.0f;
			if (otherUi.shown != to) {
				otherUi.shown = std::clamp(otherUi.shown + (otherUi.hidden ? -a_delta / kUiFadeOut : a_delta / kUiFadeIn), 0.0f, 1.0f);
				ShowOtherUi();
			} else if (otherUi.hidden) {
				ShowWidgets(0.0f, true);  // (its mod may have shown it again)
			}
		}

		// The feet stand still from the moment something is opened until it has left the hands: in the pocket, back where it lay, on
		// the ground or gone. Not by the movement controls: with those off the game keeps everybody from attacking the player.
		bool FeetStill()
		{
			if (!Active() || state.dropped) {
				return false;
			}
			if (state.phase <= Phase::kReading || Floating()) {
				return true;
			}
			return (state.phase <= Phase::kStow || state.phase == Phase::kRelease) && ItemVisible();
		}

		// the body is in the reading animation, and nothing else has a say in it
		bool OnlyReading()
		{
			return Active() && !state.dropped && state.phase >= Phase::kBring && state.phase < Phase::kRelease;
		}

		void HoldFeet()
		{
			if (const auto playerControls = RE::PlayerControls::GetSingleton(); playerControls && FeetStill()) {
				playerControls->data.moveInputVec = {};
				playerControls->data.prevMoveVec = {};
				playerControls->data.autoMove = false;
			}
		}

		// The controls a reading has given back. Who keeps a note of them when a menu opens and sets them by it when it closes (the
		// game does for some, and mods for dialogues) brings back what was off while the book was open, and it would stay off.
		struct
		{
			std::uint32_t flags{ 0 };
			float         left{ 0.0f };
		} given;

		constexpr float kWatchGiven = 3.0f;  // seconds after the last menu
		constexpr std::array kHeldControls{ Flag::kLooking, Flag::kActivate, Flag::kMenu, Flag::kPOVSwitch, Flag::kFighting, Flag::kWheelZoom, Flag::kJumping };

		void WatchGiven(float a_delta)
		{
			constexpr auto bits = [](auto... a_flags) { return (static_cast<std::uint32_t>(a_flags) | ...); };
			constexpr auto kSurely = bits(Flag::kLooking, Flag::kMenu);
			if (given.flags == 0) {
				return;
			}
			const auto ui = RE::UI::GetSingleton();
			const auto controls = RE::ControlMap::GetSingleton();
			if (!ui || !controls || ui->GameIsPaused() || CoveringMenuOpen()) {
				given.left = kWatchGiven;
				return;
			}
			// (a script that holds the player takes the movement as well: that one is left alone)
			const auto on = controls->GetRuntimeData().enabledControls.underlying();
			const auto stays = bits(Flag::kMovement, Flag::kSneaking) & ~given.flags;
			if ((given.flags & kSurely) == kSurely && (on & given.flags) == 0 && (on & stays) == stays) {
				logs::info("The controls of the reading are off again (a menu, a dialogue or a saved game brought them back as they were): on, {:X}", given.flags);
				controls->ToggleControls(static_cast<Flag>(given.flags), true, true);
				given = {};
			} else if ((given.left -= a_delta) <= 0.0f) {
				given = {};
			}
		}

		// A Scholar's Habit counts a reading only while the controls for "activate" are on (and has its thought only if they are on right
		// after it). With that mod, on a seat, they stay on, and the key itself is held.
		bool HoldActivateKey()
		{
			if (state.heldActivate) {
				return true;
			}
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto actorState = player ? player->AsActorState() : nullptr;
			const auto playerControls = RE::PlayerControls::GetSingleton();
			RE::PlayerInputHandler* const key = playerControls ? playerControls->activateHandler : nullptr;
			if (!key || !actorState || actorState->GetSitSleepState() != RE::SIT_SLEEP_STATE::kIsSitting || !ScholarsHabit::Wanted() || !key->IsInputEventHandlingEnabled()) {
				return false;
			}
			key->SetInputEventHandlingEnabled(false);
			state.heldActivate = key;
			return true;
		}

		void DisableControls()
		{
			const auto controls = RE::ControlMap::GetSingleton();
			if (!controls) {
				return;
			}
			if (InputMenuOpen()) {
				state.menuOver = true;
				return;  // (once it is closed)
			}
			given = {};
			for (const auto flag : kHeldControls) {
				if (flag == Flag::kActivate && HoldActivateKey()) {
					continue;
				}
				if (controls->AreControlsEnabled(flag)) {
					controls->ToggleControls(flag, false, false);
					state.disabledControls.push_back(flag);
				}
			}
			// the feet and the sneak key (switching the sneaking controls off makes the player stand up)
			if (const auto playerControls = RE::PlayerControls::GetSingleton(); playerControls && !state.feetHeld) {
				for (RE::PlayerInputHandler* handler : std::initializer_list<RE::PlayerInputHandler*>{ playerControls->movementHandler,
						 playerControls->autoMoveHandler, playerControls->sneakHandler }) {
					if (handler && handler->IsInputEventHandlingEnabled()) {
						handler->SetInputEventHandlingEnabled(false);
						state.heldHandlers.push_back(handler);
					}
				}
				state.feetHeld = true;
				HoldFeet();
			}
			if (const auto camera = RE::PlayerCamera::GetSingleton(); camera && camera->GetRuntimeData2().allowAutoVanityMode) {
				camera->GetRuntimeData2().allowAutoVanityMode = false;
				state.vanityOff = true;
			}
		}

		// (the feet are held longer than the rest, see FeetStill)
		void RestoreControls(bool a_feet = true)
		{
			if (const auto key = std::exchange(state.heldActivate, nullptr)) {
				key->SetInputEventHandlingEnabled(true);
			}
			if (std::exchange(state.vanityOff, false)) {
				if (const auto camera = RE::PlayerCamera::GetSingleton()) {
					camera->GetRuntimeData2().allowAutoVanityMode = true;
				}
			}
			if (a_feet) {
				for (const auto handler : state.heldHandlers) {
					handler->SetInputEventHandlingEnabled(true);
				}
				state.heldHandlers.clear();
				state.feetHeld = false;
			}
			if (const auto controls = RE::ControlMap::GetSingleton()) {
				std::erase_if(state.disabledControls, [&](Flag a_flag) {
					if (!a_feet && (a_flag == Flag::kJumping || a_flag == Flag::kMovement)) {
						return false;
					}
					controls->ToggleControls(a_flag, true, true);  // (in the game's own note of them too)
					given.flags |= static_cast<std::uint32_t>(a_flag);
					given.left = kWatchGiven;
					return true;
				});
			}
		}

		// Whose function a hooked place leads to now: another mod may have put itself there after us.
		std::string OwnerOf(std::uintptr_t a_table, std::size_t a_index)
		{
			return Hook::NameOf(Hook::ModuleOf(reinterpret_cast<void* const*>(a_table)[a_index]));
		}

		// Should they walk all the same (a mod with a way of its own to move the player), the game's own switch for it is used as
		// well, and the log says who is in the way. Only when a movement key is down: ships and pushes move the player too.
		void WatchFeet(float a_delta)
		{
			constexpr float kWalks = 30.0f;  // units a second
			if (state.feetWatch < 0.0f || !FeetStill() || state.seated) {
				return;
			}
			const float speed = std::hypot(state.feetSpeed.x, state.feetSpeed.y);
			state.feetWatch = speed > kWalks && GetTickCount64() < moveWish.load() + 150 ? state.feetWatch + a_delta : 0.0f;
			if (state.feetWatch < 0.25f) {
				return;
			}
			state.feetWatch = -1.0f;
			const auto playerControls = RE::PlayerControls::GetSingleton();
			const auto input = playerControls ? playerControls->data.moveInputVec : RE::NiPoint2{};
			const bool handled = playerControls && playerControls->movementHandler && playerControls->movementHandler->IsInputEventHandlingEnabled();
			logs::warn("The player walks at {:.0f} units a second though the feet are held: input {:.2f} {:.2f}, movement keys {}, ModifyMovementData is {}'s, MovementHandler::CanProcess {}'s, "
					   "phase {}. The movement controls are switched off too",
				speed, input.x, input.y, handled ? "on" : "off", OwnerOf(RE::VTABLE_PlayerCharacter[0].address(), kModifyMovementData),
				OwnerOf(RE::VTABLE_MovementHandler[0].address(), 0x01), static_cast<int>(state.phase));
			if (const auto controls = RE::ControlMap::GetSingleton(); controls && controls->AreControlsEnabled(Flag::kMovement)) {
				controls->ToggleControls(Flag::kMovement, false, false);
				state.disabledControls.push_back(Flag::kMovement);
			}
		}

		// A menu opened while something is read (a question a mod asks about the book): nothing of it could be chosen, the keys were
		// still the reading's. They go to it right away: with the game paused our update doesn't run any more.
		void MenuOver()
		{
			RestoreControls();
			state.menuOver = true;
		}

		// ... and when it is closed the reading has them again
		void UpdateMenuOver()
		{
			if (const auto ui = RE::UI::GetSingleton(); ui && !state.menusBefore.empty()) {
				std::erase_if(state.menusBefore, [&](const RE::IMenu* a_menu) {
					return std::ranges::none_of(ui->menuStack, [&](const auto& a_open) { return a_open.get() == a_menu; });
				});
			}
			if (!state.menuOver || InputMenuOpen()) {
				return;
			}
			state.menuOver = false;
			mouseX = 0;
			mouseY = 0;
			if ((Out() || Floating()) && !state.leaving && !state.closeAsked && !closeRequested) {
				logs::debug("The menu over the reading is closed: reading on");
				DisableControls();
			}
		}

		// ---- the models ----

		// A copied model's shapes still fade with the model they were copied from: they get the copy's own fade, kept at fully shown.
		void OwnFade(RE::NiAVObject* a_model)
		{
			if (!a_model) {
				return;
			}
			const auto own = a_model->AsFadeNode();
			int        others = 0;
			RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* a_geometry) {
				if (const auto property = a_geometry->GetGeometryRuntimeData().shaderProperty.get(); property && property->fadeNode != own) {
					property->fadeNode = own;
					++others;
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			if (own) {
				own->GetRuntimeData().currentFade = 1.0f;
			}
			if (others) {
				logs::debug("{}: {} shapes faded with another model, now with their own", a_model->name.c_str(), others);
			}
		}

		RE::NiPointer<RE::NiAVObject> LoadModel(const char* a_path)
		{
			if (!a_path || !*a_path) {
				return nullptr;
			}
			RE::NiPointer<RE::NiNode> loaded;
			if (RE::BSModelDB::Demand(a_path, loaded, RE::BSModelDB::DBTraits::ArgsType{}) != RE::BSResource::ErrorCode::kNone || !loaded) {
				logs::warn("Couldn't load the model {}", a_path);
				return nullptr;
			}
			// the database keeps the original: ours is a copy
			const auto                    copy = loaded->Clone();
			RE::NiPointer<RE::NiAVObject> node{ copy ? netimmerse_cast<RE::NiAVObject*>(copy) : nullptr };
			if (node) {
				node->local = {};
				node->SetAppCulled(true);
				RE::NiUpdateData update{};
				node->Update(update);  // world = model space until it's placed: the metrics read it
				OwnFade(node.get());
			}
			return node;
		}

		void Detach(const RE::NiPointer<RE::NiAVObject>& a_object)
		{
			if (a_object && a_object->parent) {
				a_object->parent->DetachChild(a_object.get());
			}
		}

		// What the hands hold hangs from the node the character hangs from, not from the character: there physics mods
		// took the book's bones for clothes and loaded the armor, hair and all their physics anew in the middle of the
		// reading pose (hands gone, a broken upper body, messy hair). The node undoes its parent's transform, so what
		// hangs on it is placed in the world. Only attached and taken off in the player's update (the main thread).
		RE::NiPointer<RE::NiNode> stand;
		unsigned long             mainThread{ 0 };

		void KeepStand(bool a_needed)
		{
			const auto root = Root(false);
			const auto parent = a_needed && root ? root->parent : nullptr;
			if (!parent) {
				if (stand && stand->parent) {
					stand->parent->DetachChild(stand.get());
				}
				return;
			}
			if (!stand) {
				stand.reset(RE::NiNode::Create(2));
				if (!stand) {
					return;
				}
				stand->name = "CrimsonBooks";
			}
			if (stand->parent != parent) {
				if (stand->parent) {
					stand->parent->DetachChild(stand.get());
				}
				parent->AttachChild(stand.get(), true);
				logs::debug("The item hangs beside the character, from '{}'", parent->name.c_str());
			}
			stand->local = parent->world.Invert();
			stand->world = NiTransform{};
		}

		// a node's transform in its model's space
		NiTransform InModel(RE::NiAVObject* a_node, RE::NiAVObject* a_model)
		{
			NiTransform result;
			for (auto node = a_node; node && node != a_model; node = node->parent) {
				result = Combine(node->local, result);
			}
			return result;
		}

		// where a skinned model's vertices are right now, in the model's space
		void Vertices(RE::NiAVObject* a_model, const std::function<void(const NiPoint3&)>& a_each)
		{
			using VA = RE::BSGraphics::Vertex::Attribute;
			using VF = RE::BSGraphics::Vertex;
			RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* a_geometry) {
				const auto skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
				const auto partition = skin && !a_geometry->GetAppCulled() ? skin->skinPartition.get() : nullptr;
				if (!partition || !skin->skinData || !skin->bones || partition->numPartitions == 0) {
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				const auto buffer = partition->partitions[0].buffData;
				if (!buffer || !buffer->rawVertexData) {
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				auto              desc = buffer->vertexDesc;
				const auto        value = std::bit_cast<std::uint64_t>(desc);
				const std::size_t stride = (value & 0xF) * 4;
				if (stride == 0 || !desc.HasFlag(VF::VF_SKINNED) || !desc.HasFlag(VF::VF_VERTEX)) {
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				const auto               skinning = desc.GetAttributeOffset(VA::VA_SKINNING);
				const auto               count = skin->skinData->GetBoneCount();
				std::vector<NiTransform> bones(count);
				for (std::uint32_t i = 0; i < count; ++i) {
					if (skin->bones[i]) {
						bones[i] = Combine(InModel(skin->bones[i], a_model), skin->skinData->GetBoneDataSkinToBone(i));
					}
				}
				for (std::uint32_t v = 0; v < partition->vertexCount; ++v) {
					const auto* at = buffer->rawVertexData + static_cast<std::size_t>(v) * stride;
					NiPoint3    p;
					std::memcpy(&p, at, sizeof(float) * 3);  // (full floats in every skinned mesh of the game, whatever its flag says)
					NiPoint3 posed;
					float    sum = 0.0f;
					for (int k = 0; k < 4; ++k) {
						const float weight = Half(at + skinning + k * 2);
						const auto  bone = at[skinning + 8 + k];
						if (weight > 0.0f && bone < count) {
							posed += (bones[bone].translate + bones[bone].rotate * (p * bones[bone].scale)) * weight;
							sum += weight;
						}
					}
					if (sum > 0.5f) {
						a_each(posed / sum);
					}
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}

		// ---- the books' and letters' own animations (every vanilla book and letter has the same bones) ----

		const State::TrackBones& BonesOf(RE::NiAVObject* a_model, const Clips::Track& a_track)
		{
			for (const auto& entry : state.trackBones) {
				if (entry.model == a_model && entry.track == &a_track) {
					return entry;
				}
			}
			auto& entry = state.trackBones.emplace_back();
			entry.model = a_model;
			entry.track = &a_track;
			for (std::size_t i = 0; i < a_track.bones.size() && i < entry.bones.size(); ++i) {
				entry.bones[i] = a_model->GetObjectByName(a_track.bones[i].name);
			}
			return entry;
		}

		bool IsLeafBone(const Clips::Track& a_track, int a_bone)
		{
			return std::string_view(a_track.bones[static_cast<std::size_t>(a_bone)].name).starts_with(Clips::kLeafBones);
		}

		void ApplyTrack(RE::NiAVObject* a_model, const Clips::Track& a_track, float a_time, bool a_onlyLeaf = false)
		{
			const auto& bones = BonesOf(a_model, a_track).bones;
			for (int i = 0; i < std::ssize(a_track.bones); ++i) {
				if (bones[i] && (!a_onlyLeaf || IsLeafBone(a_track, i))) {
					const auto pose = AnimClips::TrackBone(a_track, i, a_time);
					bones[i]->local.translate = pose.translate;
					bones[i]->local.rotate = pose.rotate;
				}
			}
		}

		// a journal's strap: 0 as the animation has it (folded back), 1 closed
		void CloseStrap(RE::NiAVObject* a_model, float a_closed)
		{
			if (a_closed <= 0.0f) {
				return;
			}
			const auto& track = Clips::bookOpens;
			const auto& bones = BonesOf(a_model, track).bones;
			for (int i = 0; i < std::ssize(track.bones); ++i) {
				const auto part = std::ranges::find(kStrap, std::string_view(track.bones[i].name), [](const auto& a_part) { return std::string_view(a_part.first); });
				if (part != std::end(kStrap) && bones[i]) {
					bones[i]->local.rotate = bones[i]->local.rotate * AxisAngle({ 0.0f, 0.0f, 1.0f }, -part->second * a_closed * 3.14159265f / 180.0f);
				}
			}
		}

		// where the hands go on the model and how it is laid into them, from its rest pose
		Metrics Measure(Kind a_kind, RE::NiAVObject* a_model)
		{
			Metrics m;
			if (a_model) {
				NiPoint3 least{ FLT_MAX, FLT_MAX, FLT_MAX };
				NiPoint3 most{ -FLT_MAX, -FLT_MAX, -FLT_MAX };
				Vertices(a_model, [&](const NiPoint3& a_point) {
					least = { std::min(least.x, a_point.x), std::min(least.y, a_point.y), std::min(least.z, a_point.z) };
					most = { std::max(most.x, a_point.x), std::max(most.y, a_point.y), std::max(most.z, a_point.z) };
				});
				if (most.x >= least.x) {
					m.restCenter = (least + most) * 0.5f;
					m.restSize = (most - least).Length() * 0.5f;
				}
			}
			const auto  bound = a_model ? a_model->worldBound : RE::NiBound{};
			const float radius = bound.radius > 1.0f ? bound.radius : 14.0f;
			if (a_kind == Kind::kBook) {
				const auto pages = a_model ? a_model->GetObjectByName("Book Pages") : nullptr;
				const auto nub = a_model ? a_model->GetObjectByName("Book Pages Nub") : nullptr;
				if (pages && nub) {
					m.spineX = InModel(pages, a_model).translate.x;
					m.pageW = std::max(InModel(nub, a_model).translate.x - m.spineX, 6.0f);
				} else {
					m.pageW = radius * 1.2f;
					m.spineX = bound.center.x - m.pageW * 0.5f;
				}
				m.pageH = std::clamp(radius * 1.55f, m.pageW, m.pageW * 1.6f);
				m.rigged = pages && nub && a_model->GetObjectByName(kCoverBone) && a_model->GetObjectByName(Clips::kLeafTip) &&
				           std::abs(m.spineX - kBookSpine) < 1.0f && std::abs(m.pageW - kBookPage) < 1.5f;
				m.centerY = m.rigged ? 0.0f : bound.center.y;
				// how thick it is: the back of its right half (it stays where it is when the book opens)
				float cover = 100.0f;
				if (a_model) {
					Vertices(a_model, [&](const NiPoint3& a_point) {
						if (a_point.x > m.spineX + 0.62f * m.pageW && a_point.x < m.spineX + 0.9f * m.pageW) {
							cover = std::min(cover, a_point.z);
						}
					});
				}
				// (only told: the hands keep the hold they always had, m.cover, on every book)
				logs::debug("The book model: page {:.1f} wide, spine at {:.1f}, back at {:.2f} ({}), middle at {:.1f} {:.1f} {:.1f}, {}", m.pageW, m.spineX, cover,
					cover > 50.0f ? "not measured" : cover > -1.1f ? "thin" : cover < -2.5f ? "thick" : "normal", m.restCenter.x, m.restCenter.y, m.restCenter.z,
					m.rigged ? "the vanilla book's bones" : "other bones");
				return m;
			}
			// a letter: folded in half at rest, measured unfolded
			m.rigged = a_model && std::ranges::all_of(Clips::noteOpens.bones, [&](const auto& a_bone) { return a_model->GetObjectByName(a_bone.name) != nullptr; });
			if (m.rigged) {
				ApplyTrack(a_model, Clips::noteOpens, Clips::noteOpens.duration);
			}
			NiPoint3 least{ 1000.0f, 1000.0f, 1000.0f };
			NiPoint3 most{ -1000.0f, -1000.0f, -1000.0f };
			if (a_model) {
				Vertices(a_model, [&](const NiPoint3& a_point) {
					least = { std::min(least.x, a_point.x), std::min(least.y, a_point.y), std::min(least.z, a_point.z) };
					most = { std::max(most.x, a_point.x), std::max(most.y, a_point.y), std::max(most.z, a_point.z) };
				});
			}
			const bool measured = most.x - least.x > 4.0f && most.x - least.x < 60.0f && most.y - least.y > 4.0f && most.y - least.y < 60.0f;
			if (measured) {
				m.pageW = most.x - least.x;
				m.pageH = most.y - least.y;
				m.centerX = (least.x + most.x) * 0.5f;
				m.centerY = (least.y + most.y) * 0.5f;
			} else if (m.rigged) {
				m.pageW = Clips::kFitNoteHalf[0] * 2.0f;
				m.pageH = Clips::kFitNoteHalf[1] * 2.0f;
			} else {
				m.pageW = radius * 1.2f;
				m.pageH = radius * 1.6f;
				m.centerX = bound.center.x;
				m.centerY = bound.center.y;
			}
			logs::debug("The note model: {:.1f} x {:.1f} open{}, middle at {:.1f} {:.1f}, {}", m.pageW, m.pageH, measured ? "" : " (not measured)", m.centerX, m.centerY,
				m.rigged ? "the vanilla letter's bones" : "other bones");
			return m;
		}

		// ---- the pages on the model ----

		RE::BSLightingShaderMaterialBase* MaterialOf(const RE::BSGeometry* a_geometry)
		{
			const auto property = a_geometry ? a_geometry->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
			return property && property->material && property->material->GetType() == RE::BSShaderMaterial::Type::kLighting ?
			           static_cast<RE::BSLightingShaderMaterialBase*>(property->material) :
			           nullptr;
		}

		// The picture on a shape. (Its file is read in the background: until then the material only has a nameless stand-in, but its
		// list of textures has the path.)
		std::string PictureOn(const RE::BSGeometry* a_geometry)
		{
			const auto material = MaterialOf(a_geometry);
			if (!material) {
				return {};
			}
			if (material->diffuseTexture && !material->diffuseTexture->name.empty()) {
				return material->diffuseTexture->name.c_str();
			}
			const auto path = material->textureSet ? material->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse) : nullptr;
			return path ? path : "";
		}

		// where the game lays the text on the page: the texture coordinates of the model's (never shown) "PageText" shape
		std::optional<Pages::Area> TextArea(RE::NiAVObject* a_model)
		{
			using VF = RE::BSGraphics::Vertex;
			const auto object = a_model->GetObjectByName("PageText");
			const auto shape = object ? object->AsGeometry() : nullptr;
			const auto triangles = shape ? shape->AsTriShape() : nullptr;
			const auto buffer = shape ? shape->GetGeometryRuntimeData().rendererData : nullptr;
			if (!triangles || !buffer || !buffer->rawVertexData || !buffer->vertexDesc.HasFlag(VF::VF_UV)) {
				return std::nullopt;
			}
			auto              desc = buffer->vertexDesc;
			const std::size_t stride = (std::bit_cast<std::uint64_t>(desc) & 0xF) * 4;
			const auto        at = desc.GetAttributeOffset(VF::VA_TEXCOORD0);
			const int         count = triangles->GetTrishapeRuntimeData().vertexCount;
			float             least[2]{ 1000.0f, 1000.0f };
			float             most[2]{ -1000.0f, -1000.0f };
			for (int v = 0; v < count; ++v) {
				for (int k = 0; k < 2; ++k) {
					const float value = Half(buffer->rawVertexData + static_cast<std::size_t>(v) * stride + at + k * 2);
					least[k] = std::min(least[k], value);
					most[k] = std::max(most[k], value);
				}
			}
			const Pages::Area area{ least[0], least[1], most[0] - least[0], most[1] - least[1] };
			const bool        right = count >= 3 && area.u > -0.2f && area.v > -0.2f && area.width > 0.3f && area.height > 0.3f && area.u + area.width < 1.2f && area.v + area.height < 1.2f;
			return right ? std::optional(area) : std::nullopt;
		}

		// a letter's sheet: its page and its back get a material of their own; false: it has no page
		bool PrepareSheet(RE::NiAVObject* a_model, std::size_t a_first)
		{
			const auto object = a_model->GetObjectByName("Base Page1");
			const auto page = object ? object->AsGeometry() : nullptr;
			if (!MaterialOf(page)) {
				return false;
			}
			state.shapes[a_first] = {};
			state.shapes[a_first + 1] = {};
			state.shapes[a_first].geometry.reset(page);
			// its back: the other shape that folds with it
			RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* a_geometry) {
				if (a_geometry != page && a_geometry->GetGeometryRuntimeData().skinInstance && MaterialOf(a_geometry)) {
					state.shapes[a_first + 1].geometry.reset(a_geometry);
					return RE::BSVisit::BSVisitControl::kStop;
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			for (std::size_t i = a_first; i < a_first + 2; ++i) {
				if (const auto& shape = state.shapes[i].geometry) {
					const auto property = shape->GetGeometryRuntimeData().shaderProperty.get();
					property->SetMaterial(property->material, true);
				}
			}
			if (const auto text = a_model->GetObjectByName("PageText")) {
				text->SetAppCulled(true);
			}
			return true;
		}

		// The model's page shapes get a material of their own, and the text goes to be set for them. False: the model has none.
		bool PreparePages()
		{
			const auto model = state.takeOut.get();
			const auto page = model->GetObjectByName("Base Page1");
			const auto paper = PictureOn(page ? page->AsGeometry() : nullptr);
			if (state.kind == Kind::kNote) {
				if (!PrepareSheet(model, 0)) {
					return false;
				}
				if (state.picture) {
					const auto material = MaterialOf(state.shapes[0].geometry.get());
					material->diffuseTexture = state.picture;
					material->diffuseRenderTargetSourceIndex = -1;
					logs::debug("{}: its picture {} on the game's letter", BookName(state.pending.book), state.picture->name.c_str());
					return true;
				}
			}
			for (int i = 0; state.kind == Kind::kBook && i < 4; ++i) {
				const auto object = model->GetObjectByName(std::format("Base Page{}", i + 1));
				const auto geometry = object ? object->AsGeometry() : nullptr;
				if (!MaterialOf(geometry)) {
					return false;
				}
				state.shapes[static_cast<std::size_t>(i)].geometry.reset(geometry);
			}
			for (const auto& shape : state.shapes) {
				if (shape.geometry && state.kind == Kind::kBook) {
					const auto property = shape.geometry->GetGeometryRuntimeData().shaderProperty.get();
					property->SetMaterial(property->material, true);
				}
			}
			const auto area = TextArea(model);
			if (const auto text = model->GetObjectByName("PageText")) {
				text->SetAppCulled(true);
			}
			Pages::Book book;
			book.name = BookName(state.pending.book);
			book.text = Tags::Replace(state.pending.Text(), state.pending.extra, state.pending.ref.get().get());
			book.paper = paper;
			book.note = state.kind == Kind::kNote;
			// (the game's own books' and letters', should the model not say)
			book.area = area.value_or(book.note ? Pages::Area{ 0.1074f, 0.0421f, 0.8419f, 0.8925f } : Pages::Area{ 0.0328f, 0.0277f, 0.666f, 0.9211f });
			logs::debug("{}: model {}, paper {}, text at {:.3f} {:.3f}, {:.3f} x {:.3f}{}", book.name, model->name.c_str(), book.paper, book.area.u, book.area.v,
				book.area.width, book.area.height, area ? "" : " (not measured)");
			state.toSet = std::move(book);  // (this may be another thread)
			return true;
		}

		// a book with nothing written in it ("Ulfr's Book"): its blank pages can be turned all the same
		bool WithoutText() { return state.kind == Kind::kBook && state.textLetters == 0; }

		int PageCount()
		{
			const int count = Pages::Count();
			return count > 0 && WithoutText() ? std::max(count, (kEmptySpreads + 1) * 2) : count;
		}

		// what each shape shows: at rest both sides of the turning page have what lies under them, so it doesn't matter where it is
		std::array<int, 4> PagesOnShapes()
		{
			const auto& turn = state.turn;
			if (state.kind == Kind::kNote) {
				const auto& behind = state.secondPages;
				return TwoSided() && state.backShown ? std::array{ state.otherPage, state.page, behind[1], behind[0] } : std::array{ state.page, state.otherPage, behind[0], behind[1] };
			}
			if (turn.leaf != State::Leaf::kTurning) {
				return { state.page, state.page + 1, state.page, state.page + 1 };
			}
			const int left = std::min(turn.from, turn.to);
			return { left, left + 1, left + 2, left + 3 };
		}

		// (a page still being drawn: the shape keeps what it has; the next ones are drawn ahead)
		void UpdateShapes()
		{
			if (state.picture) {
				return;
			}
			const auto pages = PagesOnShapes();
			for (std::size_t i = 0; i < state.shapes.size(); ++i) {
				auto&      shape = state.shapes[i];
				const auto material = MaterialOf(shape.geometry.get());
				if (!material || (state.kind == Kind::kNote && i > 0 && !TwoSided())) {
					continue;
				}
				if (const auto texture = Pages::Show(pages[i])) {
					if (material->diffuseTexture.get() != texture || shape.page != pages[i]) {
						material->diffuseTexture.reset(texture);
						material->diffuseRenderTargetSourceIndex = -1;
						shape.page = pages[i];
					}
				} else if (shape.page != INT_MIN) {
					Pages::Show(shape.page);  // (kept)
				}
			}
		}

		void DrawAhead()
		{
			const int count = PageCount();
			if (state.kind == Kind::kNote) {
				for (const int page : { state.page + 1, state.page - 1 }) {
					if (page >= 0 && page < count) {
						Pages::Show(page);
					}
				}
				return;
			}
			if (state.turn.dir == 0) {
				for (const int page : { state.page + 2, state.page + 3, state.page - 1, state.page - 2 }) {
					if (page >= 0 && page < count + 1) {
						Pages::Show(page);
					}
				}
			}
		}

		void PlaySound(const char* a_name)
		{
			const auto audio = RE::BSAudioManager::GetSingleton();
			const auto player = RE::PlayerCharacter::GetSingleton();
			if (!audio || !player) {
				return;
			}
			RE::BSSoundHandle handle;
			audio->GetSoundHandleByName(handle, a_name, 0x1A);
			if (!handle.IsValid()) {
				logs::debug("Sound {} not found", a_name);
				return;
			}
			handle.SetPosition(player->GetLookingAtLocation());
			handle.Play();
		}

		// ---- where things are ----

		float BodyScale()
		{
			const auto root = Root(false);
			return root && root->world.scale > 0.0f ? root->world.scale : 1.0f;
		}

		CameraFrame BodyFrame(const NiPoint3& a_at)
		{
			// (sitting, the body faces where the seat does, whatever you look at)
			if (const auto root = state.seated ? Root(false) : nullptr) {
				return MakeCameraFrame(a_at, 0.0f, std::atan2(root->world.rotate.entry[0][1], root->world.rotate.entry[1][1]));
			}
			return MakeCameraFrame(a_at, 0.0f, Player()->data.angle.z);
		}

		NiPoint3 Feet()
		{
			const auto root = Root(false);
			return root ? root->world.translate : Player()->GetPosition();
		}

		// the hips in the 3D root (body units)
		std::optional<NiTransform> HipsInRoot()
		{
			const auto root = Root(false);
			const auto hips = root ? Hips() : nullptr;
			return hips && root->world.scale > 0.0f ? std::optional(ToLocal(root->world, hips->world)) : std::nullopt;
		}

		// Sitting on furniture, or on the ground by an idle: the hips lie low. (Read from the game's pose: the legs aren't ours then.)
		void UpdateSeat(float a_delta, bool a_first)
		{
			const auto actorState = Player()->AsActorState();
			const auto hips = HipsInRoot();
			const bool low = hips && hips->translate.z < kHipsSitting && (a_first || state.seated);
			state.seated = actorState->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || low;
			const NiPoint3 want = state.seated && hips ? hips->translate - kHipsStanding : NiPoint3{};
			state.seatShift = a_first ? want : Lerp(state.seatShift, want, 1.0f - std::exp(-5.0f * a_delta));
			if (a_first && state.seated) {
				state.legsWeight = 0.0f;
				logs::debug("Reading while sitting ({}): the hips are {:.1f} {:.1f} {:.1f} from a standing reader's",
					actorState->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal ? "furniture" : "an idle", want.x, want.y, want.z);
			}
		}

		// The eyes in the body frame. (Not where the head is now: an idle may have it down at the knees, and the camera would stay
		// that much lower for as long as you read.)
		void SetEyes()
		{
			state.eyeLocal = state.seated ? kReadingEyes + state.seatShift : kStandingEyes;
		}

		NiPoint3 EyePoint()
		{
			return BodyFrame(Feet()).ToWorld(state.eyeLocal * BodyScale());
		}

		// The eyes of the body as posed this frame, for the view through them. (The point measured at the start is only good
		// for the view over the shoulder: the inventory's camera mods turn the character right up to then, and the reading
		// body stands otherwise.)
		void FollowEyes()
		{
			const auto  root = Root(false);
			const auto  head = root ? Head() : nullptr;
			const float scale = BodyScale();
			if (!head || scale <= 0.0f) {
				return;
			}
			const auto now = ToLocal(root->world, head->world).translate + kEyesFromHead;
			if (!std::isfinite(now.x + now.y + now.z)) {
				return;
			}
			if (!std::exchange(state.eyesPosedKnown, true)) {
				state.eyesPosed = now;
				state.eyesSpeed = {};
			}
			Follow(state.eyesPosed, state.eyesSpeed, now, 14.0f, frameDelta);
		}

		NiPoint3 PosedEyes()
		{
			const auto root = Root(false);
			return root && state.eyesPosedKnown ? root->world.translate + root->world.rotate * (state.eyesPosed * root->world.scale) : EyePoint();
		}

		NiTransform Blend(const NiTransform& a_from, const NiTransform& a_to, float a_t)
		{
			NiTransform result;
			result.translate = Lerp(a_from.translate, a_to.translate, a_t);
			result.rotate = Slerp(a_from.rotate, a_to.rotate, a_t);
			result.scale = a_from.scale + (a_to.scale - a_from.scale) * a_t;
			return result;
		}

		NiPoint3 ApplyTo(const NiTransform& a_transform, const NiPoint3& a_point)
		{
			return a_transform.translate + a_transform.rotate * (a_point * a_transform.scale);
		}

		float PathAmount();
		void  KeepBodyShown();

		// ---- the reading clips ----

		bool Playing(const Clips::Clip& a_clip) { return state.clipNow.clip == &a_clip; }

		bool TurningPage() { return Playing(Clips::bookNext) || Playing(Clips::bookPrev); }

		bool IsLightClip(const Clips::Clip* a_clip)
		{
			return a_clip == &Clips::bookLight || a_clip == &Clips::noteLight || a_clip == &Clips::noteLightBack || a_clip == &Clips::mapLight;
		}

		bool Lighting() { return IsLightClip(state.clipNow.clip); }

		bool ClipOver() { return !state.clipNow.clip || state.clipNow.time >= state.clipNow.clip->duration - 0.001f; }

		// clip seconds per second
		float ClipRate(const State::ClipPlay& a_play)
		{
			const bool hurry = (state.closeAsked && (a_play.clip == &Clips::bookNext || a_play.clip == &Clips::bookPrev)) ||
			                   (IsLightClip(a_play.clip) && (state.closeAsked || pageRequested != 0 || flipRequested != 0 || gripRequested));
			return a_play.rate * (hurry ? kHurry : 1.0f) * Speed();
		}

		void PlayClip(const Clips::Clip& a_clip, float a_rate, float a_from = 0.0f)
		{
			if (!state.clipNow.clip) {
				state.clipFrom = {};
				state.clipCross = 1.0f;
			} else {
				if (state.clipCross < 1.0f) {
					state.still = state.now;  // in the middle of a blend: from the pose as it is
					state.clipFrom = {};
				} else {
					state.clipFrom = state.clipNow;
				}
				state.clipCross = 0.0f;
			}
			state.clipNow = { &a_clip, a_from, a_rate };
			state.clipStop = -1.0f;
		}

		void AdvanceClips(float a_delta)
		{
			for (auto* play : { &state.clipNow, &state.clipFrom }) {
				if (!play->clip) {
					continue;
				}
				float time = play->time + a_delta * ClipRate(*play);
				if (play == &state.clipNow && state.clipStop >= 0.0f) {
					time = std::min(time, std::max(state.clipStop, play->time));
				}
				play->time = std::min(time, play->clip->duration);
			}
			if (state.clipCross < 1.0f) {
				state.clipCross = std::min(state.clipCross + a_delta / kClipCross, 1.0f);
				if (state.clipCross >= 1.0f) {
					state.clipFrom = {};
				}
			}
			state.breath += a_delta;
		}

		void SampleClips()
		{
			const auto sample = [](const State::ClipPlay& a_play, State::Posed& a_out) {
				AnimClips::Sample(*a_play.clip, a_play.time, a_out.pose);
				AnimClips::Sample(*a_play.clip, a_play.time, a_out.legs);
				AnimClips::Sample(*a_play.clip, a_play.time, a_out.item);
			};
			if (!state.clipNow.clip) {
				return;
			}
			sample(state.clipNow, state.now);
			state.bookTime = state.now.item.time;
			if (state.clipCross >= 1.0f) {
				return;
			}
			static State::Posed from;  // (big: not on the stack)
			if (state.clipFrom.clip) {
				sample(state.clipFrom, from);
			} else {
				from = state.still;
			}
			const float t = 1.0f - Smooth(state.clipCross);
			AnimClips::Blend(state.now.pose, from.pose, t);
			AnimClips::Blend(state.now.legs, from.legs, t);
			const float shown = state.now.item.shown;
			AnimClips::Blend(state.now.item, from.item, t);
			state.now.item.shown = shown;
		}

		float Toward(float a_value, float a_target, float a_step)
		{
			return a_value < a_target ? std::min(a_value + a_step, a_target) : std::max(a_value - a_step, a_target);
		}

		// how much the body is in the clips (else in the game's animation), the legs too (not while you walk off)
		void UpdateWeights(float a_delta)
		{
			const float speed = Speed();
			float       target = 1.0f;
			float       time = kBodyIn;
			switch (state.phase) {
			case Phase::kBring:
				if (state.fromWorld) {
					time = kBringTime / speed;
				}
				break;
			case Phase::kStow:
				if (state.fromWorld) {
					time = kStowTime * 0.6f / speed;
					target = state.clock * speed > kStowTime * 0.4f ? 0.0f : 1.0f;
				} else if (state.clipNow.clip && state.clipNow.time >= state.clipNow.clip->duration - kBodyOut * ClipRate(state.clipNow)) {
					time = kBodyOut;
					target = 0.0f;
				}
				break;
			case Phase::kFloat:
				if (state.clipNow.clip && state.clipNow.time >= state.clipNow.clip->duration - kBodyOut * ClipRate(state.clipNow)) {
					time = kBodyOut;
					target = 0.0f;
				}
				break;
			case Phase::kRelease:
				time = kBodyOut;
				target = 0.0f;
				break;
			default:
				break;
			}
			state.bodyWeight = Toward(state.bodyWeight, target, a_delta / time);

			const auto feet = Feet();
			auto       step = feet - state.lastFeet;
			state.feetSpeed = state.lastFeetKnown && a_delta > 0.0f && step.Length() < 700.0f * a_delta ? step / a_delta : NiPoint3{};
			step.z = 0.0f;
			const bool moving = state.lastFeetKnown && step.Length() > 20.0f * a_delta;
			state.lastFeet = feet;
			state.lastFeetKnown = true;
			state.legsWeight = Toward(state.legsWeight, moving || state.seated ? 0.0f : 1.0f, a_delta / kLegsBack);

			// (the eyes go down to the item just before it is there; one from the world they have from the start)
			const bool coming = state.phase == Phase::kBring && !state.fromWorld && state.clipNow.clip &&
			                    state.clipNow.clip->duration - state.clipNow.time > kLookDownTime * ClipRate(state.clipNow);
			const bool going = state.phase == Phase::kStow || (state.phase == Phase::kFloat && state.tome.learned) || (state.phase == Phase::kClose && state.leaving && !state.fromWorld);
			state.lookDown = Toward(state.lookDown, coming || going ? 0.0f : 1.0f, a_delta / kLookDownTime);

			const bool up = Up();
			state.openWeight = Toward(state.openWeight, up ? 1.0f : 0.0f, a_delta * speed / 0.5f);
		}

		// The face, hair, helmet and whatever else follows the head, drawn or not. (The head
		// bone itself is left alone: shrunk, the physics hair on it went wild.)
		void HideHead(bool a_hide)
		{
			if (!a_hide) {
				if (state.headHidden) {
					state.headHidden = false;
					for (auto& part : state.hiddenHead) {
						part->SetAppCulled(false);
					}
					state.hiddenHead.clear();
				}
				return;
			}
			// (now and then again: armor and hair can be loaded anew meanwhile)
			if (state.headHidden && state.clock >= state.headChecked && state.clock < state.headChecked + 0.5f) {
				return;
			}
			state.headChecked = state.clock;
			const auto player = Player();
			const auto root = Root(false);
			const auto head = root ? Head() : nullptr;
			if (!player || !head) {
				return;
			}
			const auto hide = [](RE::NiAVObject* a_object) {
				if (a_object && !a_object->GetAppCulled()) {
					a_object->SetAppCulled(true);
					state.hiddenHead.emplace_back(a_object);
				}
			};
			const SkinNodes onHead(head);
			const auto before = state.hiddenHead.size();
			hide(player->GetFaceNodeSkinned());
			if (const auto& biped = player->GetBiped(false)) {
				const auto* body = biped->objects[RE::BIPED_OBJECTS::kBody].partClone.get();
				const auto* hands = biped->objects[RE::BIPED_OBJECTS::kHands].partClone.get();
				const auto* forearms = biped->objects[RE::BIPED_OBJECTS::kForearms].partClone.get();
				for (const auto slot : { RE::BIPED_OBJECTS::kHead, RE::BIPED_OBJECTS::kHair, RE::BIPED_OBJECTS::kLongHair, RE::BIPED_OBJECTS::kCirclet,
						 RE::BIPED_OBJECTS::kEars }) {
					if (const auto part = biped->objects[slot].partClone.get(); part && part != body && part != hands && part != forearms) {
						hide(part);
					}
				}
			}
			RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) {
				const auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
				bool        follows = false;
				if (skin && skin->skinData && skin->bones) {
					std::uint32_t bones = 0;
					std::uint32_t on = 0;
					for (std::uint32_t i = 0; i < skin->skinData->GetBoneCount(); ++i) {
						if (const auto* bone = skin->bones[i]) {
							++bones;
							on += onHead.Has(bone) ? 1 : 0;
						}
					}
					follows = bones > 0 && on * 2 > bones;
				} else {
					follows = onHead.Has(a_geometry);
				}
				if (follows) {
					hide(a_geometry);
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			if (!state.headHidden || state.hiddenHead.size() != before) {
				logs::debug("Eyes' view: {} parts of the head not drawn", state.hiddenHead.size());
			}
			state.headHidden = true;
		}

		// an item from the world on its way: a curve from where it lay up to the hands
		NiTransform PathTransform(const NiTransform& a_from, const NiTransform& a_to, float a_t)
		{
			const float    t = Smoother(a_t);
			const NiPoint3 side = (a_from.translate + a_to.translate) * 0.5f + NiPoint3{ 0.0f, 0.0f, 12.0f * BodyScale() };
			const NiPoint3 a = Lerp(a_from.translate, side, t);
			const NiPoint3 b = Lerp(side, a_to.translate, t);
			NiTransform    world;
			world.translate = Lerp(a, b, t);
			world.rotate = Slerp(a_from.rotate, a_to.rotate, Smooth(a_t));
			world.scale = a_from.scale + (a_to.scale - a_from.scale) * t;
			return world;
		}

		// an item from the world: 0 = where it lay, 1 = in the hands
		float PathAmount()
		{
			const float speed = Speed();
			switch (state.phase) {
			case Phase::kBring:
				return std::min(state.clock * speed / kBringTime, 1.0f);
			case Phase::kStow:
				return 1.0f - std::min(state.clock * speed / kStowTime, 1.0f);
			case Phase::kRelease:
				return state.lowering ? 1.0f : 0.0f;
			default:
				return 1.0f;
			}
		}

		bool ItemVisible()
		{
			if (state.phase == Phase::kNone || (state.phase == Phase::kRelease && !state.lowering) || state.tome.learned) {
				return false;
			}
			return state.fromWorld || state.now.item.shown > 0.5f;
		}

		// ---- placing the item and posing the arms ----

		void PlaceModel(RE::NiAVObject* a_model, const NiTransform& a_world)
		{
			const auto parent = stand.get();
			if (!parent || !parent->parent) {
				return;
			}
			if (a_model->parent != parent) {
				Detach(RE::NiPointer<RE::NiAVObject>(a_model));
				parent->AttachChild(a_model, true);
			}
			a_model->local = ToLocal(parent->world, a_world);
			a_model->SetAppCulled(false);
			if (const auto fade = a_model->AsFadeNode()) {
				fade->GetRuntimeData().currentFade = 1.0f;
			}
			RE::NiUpdateData update{};
			a_model->Update(update);
			// (shapes with bones too: worked out from where the bones were the frame before)
			const float reach = 45.0f * std::max(a_world.scale, 0.3f);
			RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* a_geometry) {
				a_geometry->worldBound = { a_world.translate, reach };
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			a_model->worldBound = { a_world.translate, reach };
			parent->worldBound = { a_world.translate, reach };
			if (state.fromWorld && state.worldModel) {
				state.worldModel->SetAppCulled(true);  // (from here on it's in the hands)
			}
		}

		void HideModels()
		{
			if (state.takeOut && !state.handed.on) {
				state.takeOut->SetAppCulled(true);
				if (state.second) {
					state.second->SetAppCulled(true);
				}
			}
		}

		void ReleaseBody()
		{
			if (state.posed) {
				Body::Release();
				state.posed = false;
			}
		}

		bool ReadyBody()
		{
			const auto root = Root(false);
			if (!root) {
				return false;
			}
			if (Body::Ready() && !Body::Uses(root)) {
				Body::Release();
			}
			// (now and then: a mod that swaps meshes all the time doesn't hold us up)
			static std::uint64_t lookedUp = 0;
			if (Body::MeshesChanged() && GetTickCount64() - lookedUp > 500) {
				lookedUp = GetTickCount64();
				logs::info("The body's meshes changed meanwhile (armor loaded anew?): the arms are looked up again");
				Body::Release();
			}
			if (!Body::Ready()) {
				state.fingers.reset();
				state.leftArm.reset();
			}
			return Body::Ready() || Body::Setup(Player());
		}

		// ---- a letter or a map: which clips, which size
		const Clips::Clip& NoteOutClip() { return state.metrics.wide ? Clips::mapOut : Clips::noteOut; }
		const Clips::Clip& NoteReadClip() { return state.metrics.wide ? Clips::mapRead : Clips::noteRead; }
		const Clips::Clip& NoteInClip() { return state.metrics.wide ? Clips::mapIn : Clips::noteIn; }
		const float (&NoteHalf())[2] { return state.metrics.wide ? Clips::kFitMapHalf : Clips::kFitNoteHalf; }

		// ---- the item in the hands of the clips ----
		// The item's space: x right, y up the page, z to the reader, body units; a book's origin is its model's, a letter's
		// the middle of the sheet (AnimClips::Item).

		// how much bigger than the item the clips were made for (a letter; books are all as big)
		NiPoint3 Growth()
		{
			const auto& m = state.metrics;
			return state.kind == Kind::kNote ? NiPoint3{ m.pageW * 0.5f / NoteHalf()[0], m.pageH * 0.5f / NoteHalf()[1], 1.0f } : NiPoint3{ 1.0f, 1.0f, 1.0f };
		}

		// a book with other bones than the vanilla ones: its page as wide as theirs
		float OtherBookFit()
		{
			return state.metrics.rigged ? 1.0f : std::clamp(kBookPage / std::max(state.metrics.pageW, 1.0f), 0.3f, 3.0f);
		}

		// The hand's wrist on the item: the fingertips stay where they grip it, whatever its size. The clips were made for the
		// male skeleton's hands; the female one's are smaller (0.85), their fingers ended up in front of the letter: such a hand
		// holds it closer to the corner between its thumb and fingers.
		NiPoint3 WristOn(int a_side, const AnimClips::Item::Hand& a_hand, const NiPoint3& a_growth)
		{
			NiPoint3 wrist = a_hand.wrist + NiPoint3{ a_hand.grip.x * (a_growth.x - 1.0f), a_hand.grip.y * (a_growth.y - 1.0f), a_hand.grip.z * (a_growth.z - 1.0f) };
			if (state.kind == Kind::kNote) {
				const float    out = a_side == 0 ? -1.0f : 1.0f;
				const NiPoint3 corner{ out * NoteHalf()[0] * a_growth.x, -NoteHalf()[1] * a_growth.y, kSheetMiddle };
				wrist = corner + (wrist - corner) * Body::HandSize(static_cast<Body::Side>(a_side));
			}
			return wrist;
		}

		// Thick gloves came through the letter: the fingers that do are turned back behind it, while the hand has its front to
		// the reader (from its back they lie on top).
		void FitFingers()
		{
			const NiPoint3 growth = Growth();
			if (!state.fingers) {
				auto& fingers = state.fingers.emplace();
				static AnimClips::Pose pose;  // (big: not on the stack)
				for (int side = 0; side < 2; ++side) {
					AnimClips::Item item;
					AnimClips::Sample(NoteReadClip(), 0.0f, pose);
					AnimClips::Sample(NoteReadClip(), 0.0f, item);
					AnimClips::Grip(pose, item, side == 0 && !state.metrics.wide, 1.0f);
					const auto& hand = item.hands[side];
					fingers[side].wrist = hand.wrist;
					fingers[side].turns = Fingers::Fit(Root(false), side, pose,
						{ WristOn(side, hand, growth), hand.rotate, NoteHalf()[0] * growth.x, NoteHalf()[1] * growth.y });
				}
			}
			for (int side = 0; side < 2; ++side) {
				const auto& fitted = (*state.fingers)[side];
				const auto& hand = state.fitted.item.hands[side];
				const float away = hand.wrist.GetDistance(fitted.wrist);
				Fingers::Apply(state.fitted.pose, side, fitted.turns, hand.holds * (1.0f - Smooth(Clamp01((away - 0.5f) / 3.0f))));
			}
		}

		// The left arm comes round the lower corner of an open book: thick cuffs and gauntlets cut through its page. The hand holds it
		// a little lower then, as far as what is worn needs it.
		NiPoint3 AwayFromPage(int a_side)
		{
			if (a_side != 0 || state.kind != Kind::kBook) {
				return {};
			}
			const float open = Smooth(Clamp01((state.now.item.cover - 0.3f) / 0.7f));
			if (open <= 0.0f) {
				return {};
			}
			if (!state.leftArm) {
				static AnimClips::Pose pose;  // (big: not on the stack)
				AnimClips::Item        item;
				AnimClips::Sample(Clips::bookRead, 0.0f, pose);
				AnimClips::Sample(Clips::bookRead, 0.0f, item);
				AnimClips::FitThickness(pose, item, state.metrics.cover * OtherBookFit());
				state.leftArm = Fingers::FitLeftArm(Root(false), pose, item.hands[0].wrist, item.hands[0].rotate);
			}
			return *state.leftArm * (open * Clamp01(state.fitted.item.hands[0].holds));
		}

		// the middle of the spread or the sheet (the item's space)
		NiPoint3 ItemMiddle()
		{
			// (closed: the front cover, on the right of the spine)
			const float closed = 1.0f - Clamp01(state.now.item.cover);
			return state.kind == Kind::kBook ? NiPoint3{ (kBookSpine + 0.5f * kBookPage * closed) * Clips::kFitBookScale, 0.0f, 0.0f } : NiPoint3{};
		}

		// where the posed hands have it (between them, when both do)
		NiTransform InHands()
		{
			const float    scale = BodyScale();
			const NiPoint3 growth = Growth();
			const auto&    hands = state.fitted.item.hands;
			const auto     from = [&](int a_side) {
				const auto  hand = Body::HandWorld(static_cast<Body::Side>(a_side));
				NiTransform item;
				item.rotate = hand.rotate * hands[a_side].rotate.Transpose();
				item.translate = hand.translate - item.rotate * (WristOn(a_side, hands[a_side], growth) * scale);
				item.scale = scale;
				return item;
			};
			const float left = hands[0].holds;
			const float right = hands[1].holds;
			const float share = left + right > 0.01f ? left / (left + right) : 0.0f;
			NiTransform item = share <= 0.001f ? from(1) : share >= 0.999f ? from(0) : Blend(from(1), from(0), share);

			if (const float tilted = Smooth(state.tiltWeight); state.kind == Kind::kNote && tilted > 0.0f) {
				// (about the corner under the thumb, whichever side of the letter is up: the wrist turns with it)
				const auto      frame = BodyFrame(Feet());
				const NiMatrix3 undone = item.rotate.Transpose();
				const NiPoint3  pivot{ 0.85f * (1.0f - 2.0f * share) * NoteHalf()[0] * growth.x, -0.85f * NoteHalf()[1] * growth.y, 0.0f };
				NiTransform     local;
				local.rotate = AxisAngle(undone * frame.up, -state.tiltSide.now * tilted) * AxisAngle(undone * frame.right, -state.tiltUp.now * tilted);
				local.translate = pivot - local.rotate * pivot;
				item = Combine(item, local);
			}
			return item;
		}

		// how far a letter is unfolded
		float NoteUnfolded()
		{
			if (state.fromWorld) {
				return state.phase == Phase::kBring || state.phase == Phase::kStow ? Smooth(PathAmount()) : 1.0f;
			}
			if (Playing(Clips::mapOut)) {
				return Clamp01((state.clipNow.time - kMapUnfoldFrom) / kUnfoldTime);
			}
			if (Playing(Clips::mapIn)) {
				return 1.0f - Clamp01((state.clipNow.time - kMapFoldFrom) / kMapFoldTime);
			}
			if (Playing(Clips::noteOut)) {
				return Clamp01((state.clipNow.time - kUnfoldFrom) / kUnfoldTime);
			}
			if (Playing(Clips::noteIn)) {
				return 1.0f - Clamp01(state.clipNow.time / kFoldTime);
			}
			return 1.0f;
		}

		NiTransform HalfInHand(float a_unfolded);

		// a wide map's sheet in the hands: a letter's a quarter turn to the left (its lower half is the right one then)
		NiTransform OnItsSide()
		{
			NiTransform result;
			if (state.metrics.wide) {
				result.rotate = AxisAngle({ 0.0f, 0.0f, 1.0f }, 0.5f * 3.14159265f);
			}
			return result;
		}

		// the model in the item's space (a letter: as far unfolded)
		NiTransform ModelInItem(float a_unfolded)
		{
			const auto& m = state.metrics;
			NiTransform model;
			if (state.kind == Kind::kBook) {
				model.scale = Clips::kFitBookScale * OtherBookFit();
				if (!m.rigged) {
					model.translate = NiPoint3{ kBookSpine, 0.0f, 0.0f } * Clips::kFitBookScale - NiPoint3{ m.spineX, m.centerY, 0.0f } * model.scale;
				}
				return model;
			}
			const auto turned = [&](const NiPoint3& a_axis) {
				NiTransform half;
				half.rotate = AxisAngle(a_axis, 3.14159265f);
				model = Combine(model, half);
			};
			if (state.backShown && !TwoSided()) {
				turned({ 0.0f, 1.0f, 0.0f });  // turned over, and no text on its back: its front is turned to the reader
			}
			model = Combine(model, OnItsSide());
			turned({ 0.0f, 0.0f, 1.0f });  // the letters' models have their page upside down
			NiTransform centred;
			centred.translate = { -m.centerX, -m.centerY, 0.0f };
			model = Combine(model, centred);
			return Combine(model, HalfInHand(a_unfolded));
		}

		// a letter folded: the half in the hand stays where it is (it's the one that swings in the game's own animation)
		NiTransform HalfInHand(float a_unfolded)
		{
			return state.kind == Kind::kNote && state.metrics.rigged && a_unfolded < 1.0f ?
			           AnimClips::TrackBone(Clips::noteHeld, 0, a_unfolded * Clips::noteHeld.duration) :
			           NiTransform{};
		}

		// the hand on the item (where the clip already has it, unless the item is another size, thickness or moved)
		Body::HandGoal ClipHand(int a_side, const NiTransform& a_item, const NiPoint3& a_growth, float a_weight)
		{
			const auto&    hand = state.fitted.item.hands[a_side];
			Body::HandGoal goal;
			goal.weight = a_weight;
			goal.rotation = a_item.rotate * hand.rotate;
			const float scale = Body::HandWorld(static_cast<Body::Side>(a_side)).scale;
			goal.palm = ApplyTo(a_item, WristOn(a_side, hand, a_growth) + AwayFromPage(a_side)) + goal.rotation * (kPalm * scale);
			return goal;
		}

		// The model's own bones: a book closed, opening, closing with the hands; read, the page the hand turns goes with the hand
		// and stays where it put it. A letter unfolds and folds with the hands.
		void PoseModel(RE::NiAVObject* a_model)
		{
			if (!a_model || !state.metrics.rigged) {
				return;
			}
			if (state.kind == Kind::kNote) {
				ApplyTrack(a_model, Clips::noteOpens, NoteUnfolded() * Clips::noteOpens.duration);
				return;
			}
			auto& turn = state.turn;
			switch (state.phase) {
			case Phase::kOpen:
			case Phase::kReading:
			case Phase::kFloat:  // (it stays open till nothing is left of it)
				ApplyTrack(a_model, Clips::bookOpens, state.openTime);
				break;
			case Phase::kClose:
				ApplyTrack(a_model, Clips::bookCloses, Playing(Clips::bookClose) ? state.bookTime : 0.0f);
				break;
			case Phase::kRelease:
				if (Playing(Clips::bookClose)) {
					ApplyTrack(a_model, Clips::bookCloses, state.bookTime);
					break;
				}
				[[fallthrough]];
			default:
				ApplyTrack(a_model, state.closedOnce ? Clips::bookCloses : Clips::bookOpens, state.closedOnce ? 1.0f : 0.0f);
				break;
			}
			if (turn.leaf == State::Leaf::kTurning) {
				ApplyTrack(a_model, turn.leafDir > 0 ? Clips::pageForward : Clips::pageBack, turn.leafTime, true);
			}
			if (state.fromWorld && (state.phase == Phase::kBring || state.phase == Phase::kStow)) {
				CloseStrap(a_model, 1.0f - Smooth(PathAmount()));
			}
			const auto& track = Clips::bookOpens;
			const auto& bones = BonesOf(a_model, track).bones;
			for (int i = 0; i < std::ssize(track.bones); ++i) {
				if (!bones[i] || !IsLeafBone(track, i)) {
					continue;
				}
				if (turn.leaf == State::Leaf::kStill) {
					bones[i]->local.rotate = state.leafShown[i].rotate;
					bones[i]->local.translate = state.leafShown[i].translate;
				} else {
					state.leafShown[i] = bones[i]->local;
				}
			}
		}

		// the mouse or the right stick tilts the letter that is read; it comes back by itself
		void UpdateTilt(float a_delta, int x, int y)
		{
			const bool  on = state.kind == Kind::kNote && state.phase == Phase::kReading && state.over.dir == 0 && state.change.dir == 0 && state.gripTime >= 1.0f && state.zoom.want < kZoomedIn;
			const float step = std::min(a_delta, 0.05f);
			state.tiltWeight = std::clamp(state.tiltWeight + (on ? 2.5f : -4.0f) * step, 0.0f, 1.0f);
			const auto move = [&](State::Tilt& a_tilt, int a_mouse, float a_stick, float a_most) {
				a_tilt.want = on ? std::clamp(a_tilt.want + static_cast<float>(a_mouse) * kTiltMouse, -a_most, a_most) : a_tilt.want;
				if (const float pushed = std::abs(a_stick) > 0.15f ? a_stick * a_most : 0.0f; on && pushed != 0.0f) {
					a_tilt.want = std::lerp(a_tilt.want, pushed, 1.0f - std::exp(-8.0f * step));
				} else {
					a_tilt.want *= std::exp(-kTiltBack * step);
				}
				// (no jump in its speed: the paper would crack like a whip)
				a_tilt.speed += ((a_tilt.want - a_tilt.now) * (kTiltFollow * kTiltFollow) - a_tilt.speed * (2.0f * kTiltFollow)) * step;
				a_tilt.now += a_tilt.speed * step;
			};
			move(state.tiltSide, x, stickX.load(), kTiltMost);
			move(state.tiltUp, -y, stickY.load(), kTiltMostUp);
		}

		// ... and the camera goes with it; that stays where the mouse left it. (Zoomed in the mouse moves the view over the page.)
		void UpdateLook(float a_delta, int x, int y)
		{
			const bool  on = Up() && !state.leaving && state.zoom.want < kZoomedIn;
			const float step = std::min(a_delta, 0.05f);
			state.lookWeight = std::clamp(state.lookWeight + (on ? 2.5f : -3.0f) * step, 0.0f, 1.0f);
			const bool turning = state.kind == Kind::kNote && (state.over.dir != 0 || state.change.dir != 0);
			state.lookTurning = std::lerp(state.lookTurning, turning ? kLookTurning : 1.0f, 1.0f - std::exp((turning ? -8.0f : -4.0f) * step));
			const float stick[2]{ stickX.load(), stickY.load() };
			const bool  pushed = std::max(std::abs(stick[0]), std::abs(stick[1])) > 0.15f;
			state.lookByStick = pushed || (state.lookByStick && x == 0 && y == 0);
			const auto move = [&](State::Tilt& a_look, int a_mouse, float a_stick) {
				if (on && state.lookByStick) {
					a_look.want = pushed ? std::lerp(a_look.want, a_stick, 1.0f - std::exp(-8.0f * step)) : a_look.want * std::exp(-kLookBack * step);
				} else if (on) {
					a_look.want += static_cast<float>(a_mouse) * kLookMouse;
				}
				a_look.want = std::clamp(a_look.want, -1.0f, 1.0f);
				a_look.speed += ((a_look.want - a_look.now) * (kLookFollow * kLookFollow) - a_look.speed * (2.0f * kLookFollow)) * step;
				a_look.now += a_look.speed * step;
			};
			move(state.lookSide, x, stick[0]);
			move(state.lookUpward, -y, stick[1]);
		}

		std::array<float, 2> PaperHolds() { return { state.fitted.item.hands[0].holds, state.fitted.item.hands[1].holds }; }

		// the letter in the hands bends and sways: how it is held this frame (after its own bones were posed)
		void PosePaper(RE::NiAVObject* a_model, const NiTransform& a_world, float a_unfolded, const std::array<float, 2>& a_holds, float a_bent, float delta,
			const Paper::Held& a_sheet = {})
		{
			if (state.kind != Kind::kNote || !state.metrics.rigged || !stand || !stand->parent) {
				return;
			}
			Paper::Held held = a_sheet;
			held.model = a_model;
			held.world = a_world;
			held.unfolded = a_unfolded;
			// (the paper's own space is the letter's, also on its side)
			held.inItem = Combine(OnItsSide().Invert(), ModelInItem(held.unfolded));
			held.inItemFlat = Combine(OnItsSide().Invert(), ModelInItem(1.0f));
			held.wide = state.metrics.wide ? Clips::kFitMapUp : -1.0f;
			held.halfWidth = Clips::kFitNoteHalf[0];
			held.halfHeight = Clips::kFitNoteHalf[1];
			held.leftHolds = a_holds[0];
			held.rightHolds = a_holds[1];
			held.strength = kPaperStrength;
			held.bent = a_bent;
			Paper::Pose(held, stand.get(), delta, [&] { ApplyTrack(a_model, Clips::noteOpens, Clips::noteOpens.duration); });
		}

		// ---- a letter of more than one sheet

		bool IsSheetClip(const Clips::Clip* a_clip)
		{
			return a_clip && (a_clip == &Clips::noteNext || a_clip == &Clips::notePrev || a_clip == &Clips::noteNextBack || a_clip == &Clips::notePrevBack);
		}

		int FreeHand() { return state.leftHand ? 1 : 0; }

		NiTransform HandOn(const AnimClips::Item::Hand& a_hand)
		{
			NiTransform result;
			result.rotate = a_hand.rotate;
			result.translate = a_hand.wrist;
			return result;
		}

		// The side of the front sheet the one behind is on: -1 its back, 1 its front. Turned over it changes sides, while the two are
		// seen edge-on.
		float BehindSide() { return (state.backShown ? 1.0f : -1.0f) * (state.over.dir != 0 ? Clamp01(state.sheetSide / kSheetEdge) : 1.0f); }

		// where the sheet behind lies, in the front one's space
		NiTransform Behind()
		{
			const float gap = kSheetGap * BehindSide();
			const auto  in = [gap](float a_side) {
				NiTransform    place;
				const NiPoint3 held{ kSheetHeld.x * a_side, kSheetHeld.y, 0.0f };
				place.rotate = AxisAngle({ 0.0f, 0.0f, 1.0f }, kSheetTurn * a_side * 3.14159265f / 180.0f);
				place.translate = held - place.rotate * held + NiPoint3{ 0.0f, 0.0f, gap };
				return place;
			};
			const float moved = Smooth(state.gripTime);
			return Blend(in(1.0f), in(-1.0f), state.leftHand ? moved : 1.0f - moved);
		}

		// The two sheets while the free hand has one of them: the drawn one, the other (from the item). In the forward clip's time.
		std::pair<NiTransform, NiTransform> SheetPlaces()
		{
			const auto  behind = Behind();
			const auto& change = state.change;
			if (change.dir == 0 || !state.clipNow.clip) {
				return { behind, {} };
			}
			const auto& clip = *state.clipNow.clip;
			const float t = change.dir > 0 ? state.clipNow.time : clip.duration - state.clipNow.time;
			const auto  taken = HandOn(change.at[0]).Invert();
			NiTransform drawn;
			if (t > clip.letAt) {
				drawn = Blend(Combine(HandOn(change.at[1]), taken), behind, Smooth((t - clip.letAt) / kSheetSettles));
			} else if (t > clip.takeAt) {
				drawn = Combine(HandOn(state.fitted.item.hands[FreeHand()]), taken);
			}
			return { drawn, Blend(behind, {}, Smooth((t - clip.takeAt) / (clip.letAt - clip.takeAt))) };
		}

		// the free hand's wrist on the sheet it takes: the fingertips where the clip has them, however big the hand and the letter are
		NiPoint3 FreeWrist(const AnimClips::Item::Hand& a_hand)
		{
			const auto&    take = state.change.at[0];
			const auto     growth = Growth();
			const NiPoint3 smaller = (take.wrist - take.grip) * (Body::HandSize(static_cast<Body::Side>(FreeHand())) - 1.0f);
			const NiPoint3 wider{ take.grip.x * (growth.x - 1.0f), take.grip.y * (growth.y - 1.0f), 0.0f };
			return a_hand.wrist + a_hand.rotate * (take.rotate.Transpose() * (smaller + wider));
		}

		// the second sheet, by where the first one is: a_place from the item, a_first the first one's
		void PlaceSecond(const NiTransform& a_firstWorld, const NiTransform& a_first, const NiTransform& a_place, float a_unfolded, const std::array<float, 2>& a_holds,
			float a_bent, float a_delta)
		{
			const auto second = state.second.get();
			if (!second) {
				return;
			}
			const auto model = ModelInItem(a_unfolded);
			const auto item = Combine(a_firstWorld, Combine(a_first, model).Invert());
			const auto world = Combine(item, Combine(a_place, model));
			ApplyTrack(second, Clips::noteOpens, a_unfolded * Clips::noteOpens.duration);
			PlaceModel(second, world);
			Paper::Held sheet;
			sheet.on = state.takeOut.get();
			sheet.place = Combine(a_first.Invert(), a_place);
			sheet.withIt = Smooth(state.secondWith);
			sheet.side = BehindSide();
			sheet.apart = kSheetGap;
			if (state.change.dir != 0 && state.clipNow.clip) {
				const auto& clip = *state.clipNow.clip;
				const float t = state.change.dir > 0 ? state.clipNow.time : clip.duration - state.clipNow.time;
				sheet.side *= std::clamp((t - kSheetPasses) / kSheetPassing, -1.0f, 1.0f);
				sheet.apart += kSheetRelief * Smooth((t - clip.takeAt) / kSheetGrip) * (1.0f - Smooth((t - clip.letAt) / kSheetSettles));
				sheet.freeAt = state.change.at[0].grip;
				sheet.freeHolds = Smooth((t - clip.takeAt) / kSheetGrip) * (1.0f - Smooth((t - clip.letAt) / kSheetGrip));
			}
			PosePaper(second, world, a_unfolded, a_holds, a_bent, a_delta, sheet);
		}

		// edge-on: the letter's other side is the one shown from here on
		void ShowOtherSide()
		{
			auto& over = state.over;
			over.done = true;
			state.backShown = !state.backShown;
			state.otherPage = state.page;
			state.page = over.to;
			UpdateShapes();
			const auto& shown = state.shapes[TwoSided() && state.backShown ? 1 : 0];
			logs::debug("Letter turned over: page {} of {} on its {}{}", state.page + 1, PageCount(), &shown == &state.shapes[0] ? "front" : "back",
				shown.page == state.page ? "" : " (not drawn yet)");
		}

		// the light spell: the hand that has it and the middle of what it lights
		void PlaceLight()
		{
			if (!BookLight::Busy() || !state.placed) {
				return;
			}
			const int         side = state.kind == Kind::kBook || state.metrics.wide ? 1 : FreeHand();
			const auto        hand = Body::HandWorld(static_cast<Body::Side>(side));
			const NiTransform item = InHands();
			const float       half = state.kind == Kind::kBook ? 11.0f * Clips::kFitBookScale : NoteHalf()[1] * Growth().y;
			BookLight::Where({ .hand = ApplyTo(hand, kPalm), .palm = Column(hand.rotate, 1) * -1.0f, .page = state.itemPoint, .up = Column(item.rotate, 1), .tall = half * BodyScale(),
				.out = Normalized(PosedEyes() - state.itemPoint), .size = BodyScale() });
		}

		// the golden shimmer: all over what is read
		void PlaceGlint()
		{
			if (!PageGlint::Busy() || !state.placed) {
				return;
			}
			const bool        book = state.kind == Kind::kBook;
			const NiTransform item = InHands();
			const float       wide = book ? kBookPage * Clips::kFitBookScale : NoteHalf()[0] * Growth().x;
			const float       tall = book ? 11.0f * Clips::kFitBookScale : NoteHalf()[1] * Growth().y;
			PageGlint::Where({ .middle = state.itemPoint, .up = Column(item.rotate, 1), .out = Normalized(PosedEyes() - state.itemPoint), .wide = wide * BodyScale(), .tall = tall * BodyScale(),
				.size = BodyScale() });
		}

		// once a frame, after the game animated the skeletons: the body is set to the clip's pose, the item lies where its hands
		// have it, the hands stay on it
		void Pose()
		{
			if (!Active() || state.dropped || state.phase == Phase::kWaitInventory || state.phase == Phase::kSheathe) {
				ReleaseBody();
				return;
			}
			if (!Root(false)) {
				return;
			}
			KeepBodyShown();
			const float w = Smooth(state.bodyWeight);
			if (state.phase == Phase::kRelease && w <= 0.0f) {
				HideModels();
				ReleaseBody();
				return;
			}
			if (!state.clipNow.clip || !ReadyBody()) {
				return;
			}
			SampleClips();
			state.fitted = state.now;
			if (state.kind == Kind::kBook) {
				AnimClips::FitThickness(state.fitted.pose, state.fitted.item, state.metrics.cover * OtherBookFit());
			} else {
				AnimClips::Grip(state.fitted.pose, state.fitted.item, state.leftHand, state.gripTime);
				// (the letter hangs on the other hand alone, whatever this one does with a sheet)
				state.freeHolds = IsSheetClip(state.clipNow.clip) || IsSheetClip(state.clipFrom.clip) ? std::exchange(state.fitted.item.hands[FreeHand()].holds, 0.0f) : 0.0f;
				FitFingers();
			}
			if (state.lowering) {
				auto& hands = state.fitted.item.hands;
				auto& other = hands[hands[0].holds > hands[1].holds ? 1 : 0];
				other.holds *= Smooth(Clamp01((state.bodyWeight - kOneHandFrom) / (1.0f - kOneHandFrom)));
			}
			AnimClips::Breathe(state.fitted.pose, state.breath);
			Body::BeginFrame(state.fitted.pose, state.fitted.legs, w, w * Smooth(state.legsWeight));
			state.posed = true;

			// a book: the page goes with the hand from now on
			auto& turn = state.turn;
			if (turn.show) {
				turn.show = false;
				turn.leaf = State::Leaf::kTurning;
				turn.leafDir = turn.dir;
				turn.leafTime = 0.0f;
				turn.leafOver = false;
				state.page = turn.to;
				state.clipStop = -1.0f;
				PlaySound(turn.dir > 0 ? "ITMBookPageTurnForwardSD" : "ITMBookPageTurnBackwardSD");
				logs::debug("Page turned: {} -> {} of {}", turn.from + 1, turn.to + 1, PageCount());
			} else if (turn.leaf == State::Leaf::kTurning && !turn.leafOver) {
				turn.leafTime = TurningPage() ? std::max(turn.leafTime, state.bookTime) : 1.0f;
				turn.leafOver = turn.leafTime >= 0.999f;
			}
			UpdateShapes();
			if (state.phase == Phase::kOpen && Playing(Clips::bookOpen)) {
				state.openTime = state.bookTime;
			}

			const NiTransform item = InHands();
			if (state.kind == Kind::kNote) {
				const auto     camera = RE::Main::WorldRootCamera();
				const NiPoint3 eye = camera ? camera->world.translate : EyePoint();
				const NiPoint3 facing = Column(item.rotate, 2) * (state.backShown ? -1.0f : 1.0f);
				state.sheetSide = facing.Dot(Normalized(eye - item.translate));
				if (state.over.dir != 0 && !state.over.done && state.over.ready && state.sheetSide < 0.0f) {
					ShowOtherSide();
					state.sheetSide = -state.sheetSide;
				}
			}

			auto* const shown = state.takeOut.get();
			HideModels();
			if (shown && ItemVisible()) {
				PoseModel(shown);
				const auto [second, first] = state.kind == Kind::kNote && state.second ? SheetPlaces() : std::pair<NiTransform, NiTransform>{};
				NiTransform world = Combine(item, Combine(first, ModelInItem(NoteUnfolded())));
				if (state.fromWorld) {
					const float amount = PathAmount();
					world = amount >= 1.0f ? world : amount <= 0.0f ? state.worldPose : PathTransform(state.worldPose, world, amount);
				}
				PlaceModel(shown, world);
				const float passed = std::exchange(state.paperTime, 0.0f);
				PosePaper(shown, world, NoteUnfolded(), PaperHolds(), 1.0f, passed);
				PlaceSecond(world, first, second, NoteUnfolded(), PaperHolds(), 1.0f, passed);
				state.itemPoint = ApplyTo(item, ItemMiddle());
				state.placed = true;
			}
			if (state.phase == Phase::kStow && state.fromWorld && PathAmount() <= 0.0f && state.worldModel) {
				// back where it lay
				if (const auto ref = state.pending.ref.get(); ref && ref->Get3D() == state.worldModel.get() && !ref->IsDisabled()) {
					state.worldModel->SetAppCulled(false);
					if (shown) {
						shown->SetAppCulled(true);
					}
				}
			}

			Body::Goals goals;
			const NiPoint3 growth = Growth();
			for (int side = 0; side < 2; ++side) {
				auto&       goal = goals.hands[side] = ClipHand(side, item, growth, state.fitted.item.hands[side].holds * w);
				if (state.change.dir != 0 && state.freeHolds > 0.0f && side == FreeHand()) {
					goal.weight = state.freeHolds * w;
					goal.palm = ApplyTo(item, FreeWrist(state.fitted.item.hands[side])) + goal.rotation * (kPalm * Body::HandWorld(static_cast<Body::Side>(side)).scale);
				}
				// sitting, a hand that has nothing to do would hang down into the thigh: it lies on it
				const float in = state.seated ? Body::InThigh(static_cast<Body::Side>(side)) : 0.0f;
				auto&       rest = state.rest[side];
				rest = std::lerp(rest, Clamp01(in / 5.0f), 1.0f - std::exp(-7.0f * frameDelta));
				const float lies = rest * w - goal.weight;
				if (rest > 0.001f && lies > 0.0f) {
					const auto on = Body::OnThigh(static_cast<Body::Side>(side));
					if (on.weight > 0.0f) {
						const float share = lies / (lies + goal.weight);
						goal.palm = Lerp(goal.palm, on.palm, share);
						goal.rotation = Slerp(goal.rotation, on.rotation, share);
						goal.weight += lies;
					}
				}
			}
			if (state.placed) {
				goals.lookAt = state.itemPoint;
				goals.lookWeight = kLookWeight * w * Smooth(state.openWeight);
			}
			Body::Apply(goals);
			FollowEyes();
			PlaceLight();
			PlaceGlint();
		}

		// ---- the flow ----

		// the game's own 1st or 3rd person
		bool PlainCamera()
		{
			const auto camera = RE::PlayerCamera::GetSingleton();
			return camera && (camera->IsInFirstPerson() || Camera::ThirdPersonCamera());
		}

		// The Tab menu has a camera of its own (the inventory opened from it too), and the game glides back from it when it
		// closes. Such a one is waited for.
		bool PassingCamera()
		{
			const auto camera = RE::PlayerCamera::GetSingleton();
			const auto now = camera ? camera->currentState.get() : nullptr;
			return now && (now->id == RE::CameraState::kTween || now->id == RE::CameraState::kPCTransition || now->id == RE::CameraState::kAutoVanity);
		}

		int CameraId()
		{
			const auto camera = RE::PlayerCamera::GetSingleton();
			return camera && camera->currentState ? static_cast<int>(camera->currentState->id) : -1;
		}

		// the player can take something out and read now; else the game's own Book Menu opens
		// (in combat is fine: a hit makes it fall from the hands; weapons are put away first)
		const char* NotFreeReason()
		{
			const auto player = Player();
			if (!player || !player->Get3D(false) || player->IsDead()) {
				return "no player body";
			}
			if (player->IsOnMount()) {
				return "riding";
			}
			if (player->IsInKillMove() || player->IsInRagdollState()) {
				return "kill move or ragdoll";
			}
			if (player->IsInMidair()) {
				return "in the air";
			}
			const auto actorState = player->AsActorState();
			const auto sitting = actorState->GetSitSleepState();
			if (actorState->IsSwimming()) {
				return "swimming";
			}
			if (actorState->IsSneaking()) {
				return "sneaking";
			}
			if (sitting != RE::SIT_SLEEP_STATE::kNormal && sitting != RE::SIT_SLEEP_STATE::kIsSitting) {
				return "in bed, or just sitting down or getting up";
			}
			if (const auto hips = HipsInRoot(); hips && hips->rotate.entry[2][2] < 0.4f) {
				return "lying down";
			}
			if (!PlainCamera() && !PassingCamera()) {
				return "special camera";
			}
			return nullptr;
		}

		bool PlayerFree() { return NotFreeReason() == nullptr; }

		// no menu but the HUD (and the inventory with its Tab menu, when reading from it)
		bool OnlyGameMenus(bool a_inventoryAllowed)
		{
			const auto ui = RE::UI::GetSingleton();
			if (!ui) {
				return false;
			}
			if (a_inventoryAllowed) {
				for (const auto& menu : ui->menuStack) {
					if (menu && menu->menuFlags.all(RE::UI_MENU_FLAGS::kPausesGame) && !menu->menuFlags.all(RE::UI_MENU_FLAGS::kAlwaysOpen) &&
						menu.get() != ui->GetMenu(RE::InventoryMenu::MENU_NAME).get() && menu.get() != ui->GetMenu(RE::TweenMenu::MENU_NAME).get()) {
						return false;
					}
				}
				return true;
			}
			return !ui->GameIsPaused() && !ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) && !ui->IsMenuOpen(RE::Console::MENU_NAME);
		}

		// the Tab menu can come back when the inventory closes: closing keeps going for a while (UI tasks run paused)
		void CloseInventoryMenus(int a_framesLeft = 60)
		{
			for (const auto menu : { RE::InventoryMenu::MENU_NAME, RE::TweenMenu::MENU_NAME }) {
				if (MenuOpen(menu)) {
					QueueMenu(menu, RE::UI_MESSAGE_TYPE::kHide);
				}
			}
			if (a_framesLeft > 0) {
				SKSE::GetTaskInterface()->AddUITask([a_framesLeft]() {
					if (state.phase == Phase::kWaitInventory) {
						CloseInventoryMenus(a_framesLeft - 1);
					}
				});
			}
		}

		bool Carried(RE::TESObjectBOOK* a_book)
		{
			const auto player = Player();
			return player && a_book && player->GetItemCount(a_book) > 0;
		}

		void SetPhase(Phase a_phase)
		{
			state.phase = a_phase;
			state.clock = 0.0f;
			state.sounded = false;
		}

		// where the item is while it's read
		NiPoint3 HeldPoint()
		{
			const auto& held = state.kind == Kind::kBook ? Clips::kBookLook : state.metrics.wide ? Clips::kMapLook : Clips::kNoteLook;
			return BodyFrame(Feet()).ToWorld((held + state.seatShift) * BodyScale());
		}

		// the camera for what is in the hands
		View ViewOf()
		{
			if (state.tome.wide > 0.0f) {
				const float t = Smoother(state.tome.wide);
				return { Lerp(kBookView.from, kTomeView.from, t), std::lerp(kBookView.aimRight, kTomeView.aimRight, t), std::lerp(kBookView.aimUp, kTomeView.aimUp, t),
					std::lerp(kBookView.fov, kTomeView.fov, t) };
			}
			return state.kind == Kind::kBook ? kBookView : kNoteView;
		}

		// (not at the hip while it comes out of the pocket or goes back; nor where it falls)
		NiPoint3 EyeItemPoint()
		{
			const bool up = !state.leaving && (Up() || state.phase == Phase::kClose);
			return state.placed && up ? state.itemPoint : HeldPoint();
		}

		void UpdateEyeAim(float a_delta)
		{
			const auto target = EyeItemPoint();
			if (!state.eyeAimKnown) {
				state.eyeAim = target;
				state.eyeAimSpeed = {};
				state.eyeAimKnown = true;
				return;
			}
			Follow(state.eyeAim, state.eyeAimSpeed, target, 11.0f, a_delta);
		}

		// The camera height from the settings, for what is in the hands (0: normal)
		void UpdateCameraLift(float a_delta)
		{
			const auto  settings = Settings::Copy();
			const float set = state.tome.spell ? settings.cameraTomes : state.kind == Kind::kBook ? settings.cameraBooks : settings.cameraNotes;
			const float want = settings.adjustCamera ? set : 0.0f;
			state.cameraLift = std::exchange(state.cameraLiftKnown, true) ? std::lerp(want, state.cameraLift, std::exp(-6.0f * a_delta)) : want;
		}

		// a point in the body frame, in body units
		NiPoint3 InBody(const NiPoint3& a_point)
		{
			const auto frame = BodyFrame(Feet());
			const auto offset = (a_point - Feet()) / BodyScale();
			return { offset.Dot(frame.right), offset.Dot(frame.forward), offset.Dot(frame.up) };
		}

		// The game is in 3rd person while you look through the eyes: it turns its camera around the body. The body turns with
		// your look instead, as in 1st person; up and down is read from the game's camera.
		void TurnBody()
		{
			const auto player = Player();
			const auto camera = RE::PlayerCamera::GetSingleton();
			if (!state.leaving || !BackToFirstPerson() || state.seated || !player || !camera || !camera->IsInThirdPerson()) {
				return;
			}
			const auto third = static_cast<RE::ThirdPersonState*>(camera->currentState.get());
			if (const float turned = std::exchange(third->freeRotation.x, 0.0f); std::isfinite(turned) && std::abs(turned) > 1e-5f) {
				player->SetHeading(std::remainder(player->data.angle.z + turned, 2.0f * std::numbers::pi_v<float>));
			}
		}

		float LookPitch()
		{
			if (state.seated || FirstPersonView()) {
				state.lookPitch = Player()->data.angle.x;
			} else if (const auto now = Camera::GamePitch()) {
				state.lookPitch = std::clamp(state.lookPitch + *now - state.gamePitch.value_or(*now), -1.5f, 1.5f);
				state.gamePitch = now;
			}
			return state.lookPitch;
		}

		// The camera above and behind a shoulder, looking down at the hands; or at the eyes of the body as it reads, the
		// item a little below the middle of the view. Between the two it goes round the face, not through the head.
		std::optional<Camera::Pose> CameraTarget()
		{
			if (!Player() || !Root(false)) {
				return std::nullopt;
			}
			const float scale = BodyScale();
			const auto  view = ViewOf();
			const auto  held = HeldPoint();
			const auto  frame = BodyFrame(EyePoint());
			const float side = state.shoulder.x;
			const auto  mirrored = [&](const NiPoint3& a_point) { return NiPoint3{ a_point.x * side, a_point.y, a_point.z }; };
			auto        shoulder = frame.ToWorld((mirrored(view.from) + NiPoint3{ 0.0f, 0.0f, kShoulderLift * (1.0f - side * side) }) * scale);
			const auto  tuned = held + frame.right * (view.aimRight * side * scale) + frame.up * (view.aimUp * scale);
			// (zoomed in: to the item itself, and over it)
			const auto  item = state.eyeAimKnown ? state.eyeAim : EyeItemPoint();
			const float close = Smooth((state.zoom.now - 1.0f) / 0.5f);
			const auto  over = [&](const NiPoint3& a_from) {
				const auto axes = Camera::LookAxes(a_from, item);
				return item + Column(axes, 2) * (state.zoom.panXNow * scale) + Column(axes, 1) * (state.zoom.panYNow * scale);
			};
			auto        eyes = PosedEyes();
			// (from the normal places: what you read stays as large as it is at whatever height the camera is)
			state.overDistance = shoulder.GetDistance(held);
			state.eyesDistance = eyes.GetDistance(held);
			shoulder += frame.up * (state.cameraLift * scale);
			eyes += frame.up * (state.cameraLift * (state.cameraLift > 0.0f ? kEyesRaise : kEyesLower) * scale);
			const auto  shoulderLook = Lerp(tuned, over(shoulder), close);
			// (the item where the hands have it, smoothed: the hands move with the clip)
			const auto eyesLook = Lerp(item + frame.up * (kEyesAbove * scale), over(eyes), close);
			const float s = state.view;
			const auto  by = [&](const NiPoint3& a_point) { return eyes + (frame.right * a_point.x + frame.forward * a_point.y + frame.up * a_point.z) * scale; };
			const auto  first = by(mirrored(kRoundFirst));
			const auto  last = by(mirrored(kRoundLast));
			const auto  middle = Lerp(first, last, s);
			const auto  position = Lerp(Lerp(Lerp(shoulder, first, s), middle, s), Lerp(middle, Lerp(last, eyes, s), s), s);
			const auto  axes = Camera::LookAxes(position, Lerp(shoulderLook, eyesLook, s));
			if (state.turnBack.x > 0.0f) {
				// Back into the game's 1st person: you look around yourself again. The eyes keep still while the body leans over
				// to its pocket; once it isn't drawn any more they go to where the game has them.
				const auto game = MakeCameraFrame(position, LookPitch(), Player()->data.angle.z);
				const auto still = NiPoint3{ state.eyesLeft.x, std::max(state.eyesLeft.y, InBody(position).y), state.eyesLeft.z };
				const auto to = BodyFrame(Feet()).ToWorld(Lerp(state.firstEyes, still, std::clamp(state.lookUp.x, 0.0f, 1.0f)) * scale);
				return Camera::Pose{ Lerp(position, to, state.turnBack.x), Slerp(axes, FromColumns(game.forward, game.up, game.right), state.turnBack.x) };
			}
			return Camera::Pose{ position, axes };
		}

		// The last word on the camera: at the eyes it never looks so far down that the ends of the arms come into the picture.
		void KeepBodyOut(Camera::Pose& a_pose)
		{
			const float half = FieldOfView::ToHalfHeight(FieldOfView::Shown());
			const float eyes = Smooth((state.view - 0.6f) / 0.4f);
			const bool  leaving = state.phase == Phase::kRelease;
			if (!Active() || half <= 0.0f || eyes <= 0.0f) {
				HideBody(false);
				return;
			}
			if (state.dropped) {
				HideBody(false);  // (the view goes on from where it was: no jump)
			}
			constexpr float kDegree = 3.14159265f / 180.0f;
			const auto      forward = Column(a_pose.axes, 0);
			const auto      up = Column(a_pose.axes, 1);
			const float     lowest = std::atan(half) - std::lerp(kLowestPocket, kLowestReading, Smooth(state.lookDown)) * kDegree;
			const float     under = lowest - std::asin(std::clamp(forward.z, -1.0f, 1.0f));
			const float     raise = Above(under, std::lerp(kLowestSoftPocket, kLowestSoft, Smooth(state.lookDown)) * kDegree) * eyes * std::clamp(state.lookUp.x, 0.0f, 1.0f);
			const float     c = std::cos(raise);
			const float     s = std::sin(raise);
			a_pose.axes = FromColumns(forward * c + up * s, up * c - forward * s, Column(a_pose.axes, 2));
			if (state.bodyAway && !leaving && under - raise < 0.15f * kDegree && (state.view < kArmsOnly || Arms::On())) {
				HideBody(false);
			}
		}

		// the camera's own way with the mouse (UpdateLook), on top of where it is
		void LookAround(Camera::Pose& a_pose)
		{
			const float half = FieldOfView::ToHalfHeight(FieldOfView::Shown());
			const float amount = Smooth(state.lookWeight) * state.lookTurning * Smooth(Camera::Amount()) * Settings::One(&Settings::Values::lookAround);
			if (!Active() || half <= 0.0f || amount <= 0.0f) {
				return;
			}
			constexpr float kDegree = 3.14159265f / 180.0f;
			const float     eyes = Smooth((state.view - 0.6f) / 0.4f);
			const float     side = state.lookSide.now;
			const auto      turn = [&](float a_side, float a_up) {  // (radians: to the right, up)
				return AxisAngle({ 0.0f, 0.0f, 1.0f }, -a_side) * AxisAngle(Column(a_pose.axes, 2), a_up);
			};
			if (eyes < 1.0f) {
				const float much = amount * (1.0f - eyes) * kDegree;
				const auto  round = turn((kRoundSide - kRoundLess * side * state.shoulder.x) * side * much, state.lookUpward.now * kRoundUp * much);
				const auto  middle = state.eyeAimKnown ? state.eyeAim : HeldPoint();
				a_pose.position = middle + round * (a_pose.position - middle);
				a_pose.axes = round * a_pose.axes;
			}
			if (eyes > 0.0f) {
				const float much = amount * eyes * kDegree;
				const float yaw = side * kLookSide * much;
				float       up = state.lookUpward.now * kLookUp * much;
				const float edge = std::atan(half) - std::asin(std::clamp(Column(a_pose.axes, 0).z, -1.0f, 1.0f));
				const float lowest = kLookLowest * kDegree - kLookLowestSide * std::abs(yaw);
				up += Above(edge - up - lowest, kLookLowestSoft * kDegree) * eyes * Smooth(state.lookWeight);
				a_pose.axes = turn(yaw, up) * a_pose.axes;
			}
		}

		void LimitCamera(Camera::Pose& a_pose)
		{
			KeepBodyOut(a_pose);
			LookAround(a_pose);
		}

		// read through the eyes after starting in 1st person: the camera stays at the eyes, the game goes back to 1st person
		bool BackToFirstPerson() { return state.startedFirst && state.eyeWanted; }

		// The field of view while our camera is in: its own, whatever the game or another mod has (Show Player In
		// Inventory zooms in in the menus). On the way between two places the item grows or shrinks evenly: what is seen around it (the distance times
		// the tangent) goes from one to the other, not the angle.
		std::optional<float> WantedView(float a_game, float a_own)
		{
			const float amount = Camera::Amount();
			const auto  from = Camera::Start();
			const auto  at = Camera::Placed();
			if (!Active() || amount <= 0.0f || !from || !at || state.overDistance <= 1.0f || !Player() || !Root(false)) {
				return std::nullopt;
			}
			const auto  held = HeldPoint();
			const auto  mix = [](float a_a, float a_b, float a_t) { return std::exp(std::lerp(std::log(a_a), std::log(a_b), a_t)); };
			// (coming in: from the game's own; going back: to what it has then)
			const float start = std::max(from->GetDistance(held), 1.0f) * (Camera::In() ? a_own : a_game);
			const float over = state.overDistance * FieldOfView::ToHalfHeight(ViewOf().fov);
			const float eyes = std::max(state.eyesDistance, 1.0f) * FieldOfView::ToHalfHeight(kEyesFov);
			const float seen = mix(start, mix(over, eyes, state.view), amount) / state.zoom.now;
			const float now = seen / std::max(at->GetDistance(held), 1.0f);
			state.zoom.seen = 2.0f * seen;
			// (back into the game's 1st person: the field of view goes back with the look)
			return state.turnBack.x > 0.0f && BackToFirstPerson() ? mix(now, std::max(a_game, 0.01f), state.turnBack.x) : now;
		}

		// a text without its tags; a treasure map has a picture instead of letters
		struct TextCount
		{
			std::size_t letters{ 0 };
			bool        picture{ false };
		};

		TextCount CountText(const std::string& a_text)
		{
			TextCount count;
			char      closing = 0;
			for (const char c : a_text) {
				if (closing) {
					closing = c == closing ? 0 : closing;
				} else if (c == '<') {
					closing = '>';
				} else if (c == '[') {
					closing = ']';
				} else if (static_cast<unsigned char>(c) > ' ') {
					++count.letters;
				}
			}
			count.picture = Lower(a_text.c_str()).find("<img") != std::string::npos;
			return count;
		}

		// a sheet as the game's letter has it: how many corners, where they are on its picture
		struct Sheet
		{
			int   corners{ 0 };
			float least[2]{ 1000.0f, 1000.0f };
			float most[2]{ -1000.0f, -1000.0f };
			float middle[2]{};

			bool Like(const Sheet& a_other) const
			{
				bool like = corners > 0 && corners == a_other.corners;
				for (int k = 0; k < 2; ++k) {
					like = like && std::abs(least[k] - a_other.least[k]) < 0.02f && std::abs(most[k] - a_other.most[k]) < 0.02f && std::abs(middle[k] - a_other.middle[k]) < 0.02f;
				}
				return like;
			}
		};

		Sheet SheetOf(RE::BSGeometry* a_geometry)
		{
			using VF = RE::BSGraphics::Vertex;
			Sheet      sheet;
			const auto triangles = a_geometry ? a_geometry->AsTriShape() : nullptr;
			if (!triangles) {
				return sheet;
			}
			const auto& data = a_geometry->GetGeometryRuntimeData();
			const auto  partition = data.skinInstance ? data.skinInstance->skinPartition.get() : nullptr;
			const auto  buffer = partition ? (partition->numPartitions > 0 ? partition->partitions[0].buffData : nullptr) : data.rendererData;
			const int   count = partition ? static_cast<int>(partition->vertexCount) : triangles->GetTrishapeRuntimeData().vertexCount;
			if (!buffer || !buffer->rawVertexData || !buffer->vertexDesc.HasFlag(VF::VF_UV) || count <= 0) {
				return sheet;
			}
			const std::size_t stride = Mesh::Stride(buffer->vertexDesc);
			const auto        at = buffer->vertexDesc.GetAttributeOffset(VF::VA_TEXCOORD0);
			for (int v = 0; v < count; ++v) {
				for (int k = 0; k < 2; ++k) {
					const float value = Half(buffer->rawVertexData + static_cast<std::size_t>(v) * stride + at + k * 2);
					sheet.least[k] = std::min(sheet.least[k], value);
					sheet.most[k] = std::max(sheet.most[k], value);
					sheet.middle[k] += value / static_cast<float>(count);
				}
			}
			sheet.corners = count;
			return sheet;
		}

		// Some mods' notes have no text and no bones either: the game's letter as one stiff sheet, the writing painted on it (Wintersun's
		// Eldritch Pages). The game's own letter shows that picture then, and it unfolds, bends and turns as the others do.
		void PaintedNote()
		{
			const auto model = state.takeOut.get();
			if (!model || state.picture || model->GetObjectByName("Base Page1") || CountText(state.pending.Text()).letters > 0) {
				return;
			}
			auto        letter = LoadModel(kLetterModel);
			const auto  page = letter ? letter->GetObjectByName("Base Page1") : nullptr;
			const auto  sheet = SheetOf(page ? page->AsGeometry() : nullptr);
			std::string path;
			RE::BSVisit::TraverseScenegraphGeometries(model, [&](RE::BSGeometry* a_geometry) {
				if (SheetOf(a_geometry).Like(sheet)) {
					path = PictureOn(a_geometry);
				}
				return path.empty() ? RE::BSVisit::BSVisitControl::kContinue : RE::BSVisit::BSVisitControl::kStop;
			});
			if (path.empty()) {
				return;
			}
			RE::NiPointer<RE::NiTexture> texture;
			RE::BSShaderManager::GetTexture(path.c_str(), true, texture, false);
			const auto picture = texture ? netimmerse_cast<RE::NiSourceTexture*>(texture.get()) : nullptr;
			if (!picture) {
				logs::warn("The note's picture {} couldn't be loaded", path);
				return;
			}
			state.picture.reset(picture);
			state.takeOut = std::move(letter);
			logs::debug("The note is painted: {} ({}) on the game's letter", path, picture->rendererTexture ? "loaded" : "not loaded yet");
		}

		// The fishing maps (Creation Club) have their picture on the model instead of in the text, and most of those models are a map
		// glued across a book nobody sees. All of them are the size of the game's letter and laid out like it: that one shows it.
		void MapToLetter()
		{
			const auto map = state.takeOut && !state.takeOut->GetObjectByName("Base Page1") ? state.takeOut->GetObjectByName("Map") : nullptr;
			const auto path = PictureOn(map ? map->AsGeometry() : nullptr);
			if (path.empty()) {
				return;
			}
			RE::NiPointer<RE::NiTexture> texture;
			RE::BSShaderManager::GetTexture(path.c_str(), true, texture, false);  // (now, not when the game gets to it)
			const auto picture = texture ? netimmerse_cast<RE::NiSourceTexture*>(texture.get()) : nullptr;
			auto       letter = picture ? LoadModel(kLetterModel) : nullptr;
			if (!letter) {
				logs::warn("The map's picture {} couldn't be loaded", path);
				return;
			}
			state.picture.reset(picture);
			// (across a book the picture lies on its side: its right edge is the map's north)
			state.wideMap = !state.takeOut->GetObjectByName("Note Fold1") && !Clips::mapOut.frames.empty() && !Clips::mapRead.frames.empty() && !Clips::mapIn.frames.empty();
			state.takeOut = std::move(letter);
			logs::debug("The map's picture: {} ({}){}", path, picture->rendererTexture ? "loaded" : "not loaded yet", state.wideMap ? ", a wide sheet in both hands" : "");
		}

		// The fishing maps' plugin has two more nobody drew ("Fishing Map", "Map of Fishing Spots"): they show the region the player is
		// in (or was last). Any other book is itself.
		const RE::TESObjectBOOK* MapOfTheRegion(const RE::TESObjectBOOK* a_book)
		{
			constexpr auto        kPlugin = "ccBGSSSE001-Fish.esm";
			constexpr RE::FormID  kEmpty[]{ 0x070CCA, 0x070CCB };
			constexpr RE::FormID  kFirstMap = 0x070CCC;
			constexpr std::size_t kWhiterun = 7;
			// (in the order of the maps)
			constexpr std::pair<RE::FormID, const char*> kRegions[]{ { 0x01676A, "Skyrim.esm" }, { 0x01676F, "Skyrim.esm" }, { 0x016770, "Skyrim.esm" }, { 0x01676E, "Skyrim.esm" },
				{ 0x01676D, "Skyrim.esm" }, { 0x016769, "Skyrim.esm" }, { 0x01676C, "Skyrim.esm" }, { 0x016772, "Skyrim.esm" }, { 0x01676B, "Skyrim.esm" }, { 0x016E2A, "Dragonborn.esm" } };
			static std::size_t last = kWhiterun;

			const auto data = RE::TESDataHandler::GetSingleton();
			const auto player = Player();
			if (!data || !player || std::ranges::none_of(kEmpty, [&](RE::FormID a_id) { return data->LookupForm(a_id, kPlugin) == a_book; })) {
				return a_book;
			}
			const auto look = [&](const RE::BGSLocation* a_location) {
				for (int up = 0; a_location && up < 16; a_location = a_location->parentLoc, ++up) {
					for (std::size_t i = 0; i < std::size(kRegions); ++i) {
						if (data->LookupForm(kRegions[i].first, kRegions[i].second) == a_location) {
							last = i;
							return true;
						}
					}
				}
				return false;
			};
			const auto world = player->GetWorldspace();
			const bool found = look(player->GetCurrentLocation()) || (world && look(world->location));
			const auto map = data->LookupForm<RE::TESObjectBOOK>(kFirstMap + static_cast<RE::FormID>(last), kPlugin);
			logs::info("{} is an empty one: it shows {}{}", BookName(a_book), map ? BookName(map) : "nothing", found ? "" : " (the region here isn't known)");
			return map ? map : a_book;
		}

		// what comes out of the pocket: the model the game shows in its menus (its rest pose: closed / folded)
		void LoadTakeOut()
		{
			const auto& pending = state.pending;
			if (pending.book) {
				const auto art = MapOfTheRegion(pending.book)->inventoryModel;
				state.modelPath = art && art->GetModel() ? art->GetModel() : "";
				state.takeOut = LoadModel(state.modelPath.c_str());
				if (!state.takeOut) {
					state.modelPath = pending.book->GetModel() ? pending.book->GetModel() : "";
					state.takeOut = LoadModel(state.modelPath.c_str());
				}
				if (state.kind == Kind::kNote) {
					MapToLetter();
					PaintedNote();
				}
			}
			state.metrics = Measure(state.kind, state.takeOut.get());
			if (state.wideMap && state.metrics.rigged) {
				state.metrics.wide = true;
				std::swap(state.metrics.pageW, state.metrics.pageH);
				state.leftHand = false;  // (both have it)
			}
		}

		// a 3rd person camera zoomed all the way in would drop straight back into 1st person
		void ZoomOutABit()
		{
			const auto camera = RE::PlayerCamera::GetSingleton();
			if (const auto third = camera ? skyrim_cast<RE::ThirdPersonState*>(camera->GetRuntimeData().cameraStates[RE::CameraState::kThirdPerson].get()) : nullptr) {
				if (third->targetZoomOffset < 0.15f) {
					third->targetZoomOffset = third->currentZoomOffset = std::max(third->savedZoomOffset, 0.3f);
				}
			}
		}

		// the player's own idle (stretching, looking around) stopped: the reading pose is the only one
		void StopIdle()
		{
			const auto player = Player();
			const auto process = player ? player->GetActorRuntimeData().currentProcess : nullptr;
			if (process) {
				process->StopCurrentIdle(player, true);
			}
		}

		void EndGameFirst()
		{
			if (state.gameFirst) {
				state.gameFirst = false;
				Camera::FromFirstPerson(false);
				ShowBodyInFirst(false);
			}
		}

		// the hands start: the weapons are away, nothing in the way
		void BeginTakeOut()
		{
			const auto settings = Settings::Copy();
			const auto camera = RE::PlayerCamera::GetSingleton();
			ImprovedCamera::ShowBody();
			UpdateSeat(0.0f, true);
			if (!state.seated) {
				StopIdle();
			}
			state.view = 0.0f;
			state.startedFirst = FirstPersonView() && camera;
			state.lookUp.Set(state.startedFirst ? 0.0f : 1.0f);
			if (state.startedFirst) {
				if (const auto drawn = RE::Main::WorldRootCamera()) {
					state.firstEyes = InBody(drawn->world.translate);
				}
				// read through the eyes: the game camera goes to 3rd person (the body holds the book), ours stays at the eyes
				ZoomOutABit();
				if (const auto root = Root(false)) {
					state.culledInFirst = root->GetAppCulled();
				}
				camera->ForceThirdPerson();
				HideBody(true);  // (until the camera doesn't look down on it, see KeepBodyOut)
				state.lookUp.Go(1.0f, kLookUpTime);
				state.eyeWanted = true;
				state.view = 1.0f;
				state.thirdCheck = 0.0f;
			}
			state.viewMove.Set(state.view);
			SetEyes();

			// (an activated book starts on another thread: attached in the next player update then)
			if (GetCurrentThreadId() == mainThread) {
				KeepStand(true);
			}

			// a book read from the world leaves its place while it's in the hands
			state.fromWorld = false;
			if (const auto ref = state.pending.ref.get(); ref && ref->Get3D()) {
				state.worldModel.reset(ref->Get3D());
				state.worldPose = ref->Get3D()->world;
				state.falls = state.pending.book && state.pending.book->CanBeTaken() && Falling::Can(ref->Get3D());
				state.putBack = settings.putBack;
				if (stand && stand->parent) {
					state.worldModel->SetAppCulled(true);
				}
				state.fromWorld = true;
			}
			state.lookDown = state.fromWorld ? 1.0f : 0.0f;

			RememberMenus();
			DisableControls();
			if (settings.hideHud) {
				RememberWidgets();
				HideHud(true);
				state.hudHidden = true;
			}
			// (an item from the world is held right away, it comes up into the hands)
			if (state.kind == Kind::kBook) {
				PlayClip(state.fromWorld ? Clips::bookOpen : Clips::bookOut, 1.0f);
				if (state.fromWorld) {
					state.clipStop = 0.0f;
				}
			} else {
				PlayClip(state.fromWorld ? NoteReadClip() : NoteOutClip(), 1.0f);
			}
			const bool toEyes = !state.startedFirst && settings.firstPerson;
			state.eyesIn = toEyes ? kForcedWait : -1.0f;
			EasyText::Ready();
			Camera::Begin(CameraTarget, state.startedFirst ? kCameraTimeEyes : toEyes ? kForcedCamera : kCameraTime, state.startedFirst);
			SetPhase(Phase::kBring);
			logs::info("Taking out the {} {} ({}{})", KindName(state.kind), BookName(state.pending.book),
				state.startedFirst ? "through the eyes" : toEyes ? "from 3rd person to the eyes" : "over the shoulder",
				state.fromInventory ? ", from the inventory" : state.fromWorld ? ", from the world" : "");
			if (static std::string told; gamepad && told != Keys::PadText()) {
				told = Keys::PadText();
				logs::info("Read with a gamepad, to the game {}", told);
			}
		}

		// ready to start: weapons out are put away first
		void Start()
		{
			const auto player = Player();
			if (player && player->AsActorState()->IsWeaponDrawn()) {
				player->DrawWeaponMagicHands(false);
				SetPhase(Phase::kSheathe);
				logs::info("Putting the weapons away first");
				return;
			}
			BeginTakeOut();
		}

		// the text the game has for this book, without its tags: some books are empty on purpose
		void LogText()
		{
			if (state.picture) {
				logs::info("{}: its model's own picture, no letters", BookName(state.pending.book));
				return;
			}
			const auto& text = state.pending.Text();
			const auto [letters, picture] = CountText(text);
			state.textLetters = letters == 0 && picture ? -1 : static_cast<int>(letters);
			if (letters == 0 && picture) {
				logs::info("{}: a picture, no letters", BookName(state.pending.book));
			} else if (letters == 0) {
				logs::info("{} has no text in the game's data ({} characters, all tags or spaces): its pages are blank in the game too", BookName(state.pending.book),
					text.size());
			} else {
				logs::debug("{}: a text of {} letters", BookName(state.pending.book), letters);
			}
		}

		// (a learned tome has a setting of its own; one put away unused goes back like any book)
		bool BackWanted()
		{
			const auto settings = Settings::Copy();
			return state.fromInventory && !state.dropped && (state.tome.learned || state.tome.lesson == Lesson::kKept ? settings.tomeToInventory : settings.backToInventory) && OnlyGameMenus(false);
		}

		// the inventory opens again as soon as the item is in the pocket
		bool ToInventory() { return !state.fromWorld && BackWanted(); }

		// the game's own 1st person camera again, looking where you look
		void GoFirst(float a_time)
		{
			TurnBody();
			const auto camera = RE::PlayerCamera::GetSingleton();
			if (state.leaving && !state.seated && camera && camera->IsInThirdPerson()) {
				Player()->SetLooking(state.lookPitch);
				static_cast<RE::ThirdPersonState*>(camera->currentState.get())->freeRotation = {};
			}
			Camera::HandOver(a_time);
			if (camera) {
				camera->ForceFirstPerson();
				ImprovedCamera::WentFirst();
			}
		}

		void EndHandOver();
		void TellScripts(bool a_now);

		void Finish()
		{
			TellScripts(true);
			EndHandOver();
			WholeBody();
			HideHead(false);
			HideBody(false);
			if (BackToFirstPerson()) {
				GoFirst(kHandOverTime);
			}
			ReleaseBody();
			EndGameFirst();
			Paper::Drop();
			const bool falling = Tome::Falling();  // (it goes on by itself)
			if (!falling) {
				Detach(state.takeOut);
			}
			Tome::Let();
			Detach(state.second);
			BookLight::Let();
			// the world reference is back in its place (unless it was picked up)
			if (state.worldModel) {
				const auto ref = state.pending.ref.get();
				if (ref && ref->Get3D() == state.worldModel.get() && !ref->IsDisabled()) {
					state.worldModel->SetAppCulled(false);
				}
			}
			RestoreControls();
			if (state.hudHidden) {
				HideHud(false);
			}
			const bool reopen = BackWanted();
			logs::info("The {} is {}", KindName(state.kind), state.tome.learned ? "gone" : "put away");
			state = {};
			if (!falling) {
				Pages::Close();
			}
			Hints::Hide();
			if (reopen) {
				QueueMenu(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow);
			}
		}

		// the world reference picked up meanwhile: it goes behind the back like a carried one
		void CheckTaken()
		{
			if (!state.fromWorld) {
				return;
			}
			const auto ref = state.pending.ref.get();
			if (!ref || ref->IsDisabled() || ref->Get3D() != state.worldModel.get()) {
				state.fromWorld = false;
				state.worldModel.reset();
				logs::info("The {} was taken", KindName(state.kind));
			}
		}

		void BeginStow();

		// the camera leaves the eyes (it goes back to the game's place then, see UpdateGoingBack)
		void LeaveEyes()
		{
			if (!BackToFirstPerson()) {
				state.eyeWanted = false;
			}
		}

		// Dropped, taken or put away: the camera lets go of the item right away and is yours again, the hands do the rest.
		void Leave()
		{
			if (std::exchange(state.leaving, true)) {
				return;
			}
			logs::debug("The camera lets go of the {}", KindName(state.kind));
			RestoreControls(!FeetStill());
			LeaveEyes();
			mouseX = 0;
			mouseY = 0;
			stickX = 0.0f;
			stickY = 0.0f;
			if (BackToFirstPerson() && Player() && Root(false)) {
				state.eyesLeft = InBody(PosedEyes());
				state.lookPitch = Player()->data.angle.x;
				state.turnBack.Go(1.0f, kTurnBackTime);
				if (const auto camera = RE::PlayerCamera::GetSingleton(); camera && camera->IsInThirdPerson()) {
					static_cast<RE::ThirdPersonState*>(camera->currentState.get())->freeRotation.x = 0.0f;
				}
			}
		}

		// (back to the inventory: it takes over by itself, once the item is in the pocket)
		void UpdateGoingBack(float a_delta)
		{
			if (state.phase == Phase::kRelease || (state.phase == Phase::kStow && !ToInventory())) {
				Leave();
			}
			if (!state.leaving) {
				return;
			}
			state.sinceLeft += a_delta;
			if (!Camera::In() || BackToFirstPerson()) {
				return;
			}
			if (state.view <= kGoBackView || state.sinceLeft > kGoBackLatest) {
				Camera::End(kCameraTime);
			}
		}

		// a model without bones: its middle and size (the letters and journals lying in the world)
		std::optional<RE::NiBound> StillSize(RE::NiAVObject* a_model)
		{
			std::optional<RE::NiBound> result;
			bool                       bones = false;
			RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* a_geometry) {
				bones = bones || a_geometry->GetGeometryRuntimeData().skinInstance;
				const auto& bound = a_geometry->GetModelData().modelBound;
				const auto  place = InModel(a_geometry, a_model);
				if (const float size = bound.radius * place.scale; size > 1.0f && (!result || size > result->radius)) {
					result = RE::NiBound{ ApplyTo(place, bound.center), size };
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			return bones ? std::nullopt : result;
		}

		// The real one falls, its middle where ours has it (else they'd jump apart when one takes the other's place).
		bool BeginHandOver(RE::TESObjectREFR* a_ref, const NiPoint3& a_velocity, const NiPoint3& a_spin)
		{
			auto&       handed = state.handed;
			const auto& m = state.metrics;
			const auto  real = state.worldModel.get();
			const auto  still = StillSize(real);
			handed = {};
			handed.center = handed.realCenter = m.restCenter;
			float size = m.restSize;
			if (state.kind == Kind::kNote && m.rigged) {
				// (most lie folded in the world, some don't)
				const float whole = 0.5f * std::hypot(m.pageW, m.pageH);
				const bool  folds = !still || std::abs(still->radius - m.restSize) <= std::abs(still->radius - whole);
				handed.open = NoteUnfolded();
				handed.openTo = folds ? 0.0f : 1.0f;
				handed.center = folds ? ApplyTo(HalfInHand(0.0f), m.restCenter) : NiPoint3{ m.centerX, m.centerY, 0.0f };
				size = folds ? m.restSize : whole;
			} else if (state.kind == Kind::kBook && m.rigged) {
				handed.open = state.phase == Phase::kReading                             ? 0.0f :
				              state.phase == Phase::kOpen                                ? 1.0f - state.openTime :
				              Playing(Clips::bookClose)                                 ? state.bookTime :
				                                                                           1.0f;
				handed.openTo = 1.0f;
			}
			handed.scaleTo = real->world.scale;
			if (still) {
				handed.realCenter = still->center;
				handed.scaleTo *= size > 1.0f ? std::clamp(still->radius / size, 0.6f, 1.6f) : 1.0f;
			}
			handed.holds = PaperHolds();

			const auto base = Combine(state.takeOut->world, HalfInHand(state.kind == Kind::kNote ? handed.open : 1.0f).Invert());
			handed.scale = base.scale;
			NiTransform world;
			world.rotate = base.rotate;
			world.scale = real->world.scale;
			world.translate = ApplyTo(base, handed.center) - world.rotate * handed.realCenter * world.scale;
			logs::debug("Its middle falls from {:.1f} units beside where the hands have it", ApplyTo(world, handed.realCenter).GetDistance(state.itemPoint));
			if (!Falling::Let(a_ref, world, a_velocity, a_spin)) {
				return false;
			}
			handed.real = state.worldModel;
			handed.on = true;
			return true;
		}

		// the real one is shown, ours isn't any more
		void EndHandOver()
		{
			auto& handed = state.handed;
			if (!handed.on) {
				return;
			}
			handed.on = false;
			handed.real->SetAppCulled(false);
			handed.real.reset();
			HideModels();
			Detach(state.takeOut);
			Detach(state.second);
			Paper::Drop();
			logs::debug("The real one is shown again, {:.2f} s after the hands let it go", handed.time);
		}

		void UpdateHandOver(float a_delta)
		{
			auto& handed = state.handed;
			if (!handed.on) {
				return;
			}
			const auto way = Falling::Follow(a_delta);
			handed.time += a_delta;
			handed.drawn = way && way->drawn ? handed.drawn + 1 : 0;
			if (!way || !state.takeOut || (handed.time >= kHandOver && handed.drawn >= 2) || handed.time >= kHandOverLatest) {
				EndHandOver();
				return;
			}
			const float s = Smooth(Clamp01(handed.time / kHandOver));
			const float open = std::lerp(handed.open, handed.openTo, s);
			const auto  model = state.takeOut.get();
			NiTransform base;
			base.rotate = way->pose.rotate;
			base.scale = std::lerp(handed.scale, handed.scaleTo, s);
			base.translate = ApplyTo(way->pose, handed.realCenter) - base.rotate * handed.center * base.scale;
			if (state.kind == Kind::kBook) {
				if (state.metrics.rigged) {
					ApplyTrack(model, Clips::bookCloses, open);
					CloseStrap(model, Smooth(s * 2.0f - 1.0f));  // (once the cover is down)
				}
				PlaceModel(model, base);
				return;
			}
			if (state.metrics.rigged) {
				ApplyTrack(model, Clips::noteOpens, open * Clips::noteOpens.duration);
			}
			const auto world = Combine(base, HalfInHand(open));
			PlaceModel(model, world);
			const float passed = std::exchange(state.paperTime, 0.0f);
			PosePaper(model, world, open, handed.holds, 1.0f - s, passed);  // (the real one is flat)
			PlaceSecond(world, {}, Blend(Behind(), {}, s * kSheetsMeet), open, handed.holds, 1.0f - s, passed);
		}

		// the item from the world falls to the ground from where the hands have it
		void ItemFalls(const NiPoint3& a_velocity, const NiPoint3& a_spin)
		{
			const auto ref = state.pending.ref.get();
			if (ref && state.worldModel && ref->Get3D() == state.worldModel.get()) {
				if (!state.falls || !state.placed || !state.takeOut || !BeginHandOver(ref.get(), a_velocity, a_spin)) {
					state.worldModel->SetAppCulled(false);
				}
			}
			state.worldModel.reset();
			state.fromWorld = false;
			HideModels();
			if (!state.handed.on) {
				Paper::Drop();
			}
		}

		void ItemFalls(const float (&a_speed)[2])
		{
			const auto frame = BodyFrame(Feet());
			ItemFalls(frame.forward * a_speed[0] + frame.up * a_speed[1], frame.right * -1.5f);
		}

		// The arm is down: the hand opens. It falls beside the hand and turns flat on its way (on its edge it would tip over and slide).
		void ItemFallsFromHand()
		{
			state.lowering = false;
			CheckTaken();
			if (!state.fromWorld || !state.takeOut) {
				HideModels();
				Paper::Drop();
				return;
			}
			const float    scale = BodyScale();
			const auto     frame = BodyFrame(Feet());
			const NiPoint3 from = state.itemPoint - Feet();
			const float    high = std::max(from.z, 1.0f);
			const float    time = (std::sqrt(kLoweredSpeed * kLoweredSpeed + 2.0f * Falling::kGravity * high) - kLoweredSpeed) / Falling::kGravity;
			const auto     aim = [&](float a_at, const float (&a_to)[2]) {
				return std::clamp((std::clamp(a_at, a_to[0] * scale, a_to[1] * scale) - a_at) / std::max(time, 0.05f), -kAimSpeed, kAimSpeed);
			};
			const float    ahead = from.Dot(frame.forward);
			const float    aside = from.Dot(frame.right);
			const float    feet = state.feetSpeed.Length();
			const NiPoint3 along = feet > kFeetSpeed ? state.feetSpeed * (kFeetSpeed / feet) : state.feetSpeed;
			const NiPoint3 velocity = frame.forward * aim(ahead, kLandsAhead) + frame.right * aim(aside, kLandsAside) - frame.up * kLoweredSpeed + along;
			const NiPoint3 face = Column(state.takeOut->world.rotate, 2);
			const NiPoint3 flat = frame.up * (face.z < 0.0f ? -1.0f : 1.0f);
			const NiPoint3 axis = face.Cross(flat);
			const float    across = axis.Length();
			const NiPoint3 spin = across > 0.01f ? axis * (std::min(std::atan2(across, face.Dot(flat)) / std::max(time, 0.05f), kFlatSpeed) / across) : NiPoint3{};
			logs::debug("The hand lets the {} go: {:.0f} ahead of the feet, {:.0f} to the right, {:.0f} high", KindName(state.kind), ahead / scale, aside / scale, high / scale);
			ItemFalls(velocity, spin);
		}

		// put away: an item taken from the world isn't put back (unless that is set), the hands just let it go
		void LetGo(bool a_lower = true)
		{
			// (sitting, the knees are in the way; on its way up it isn't in the hands yet)
			state.lowering = a_lower && !state.seated && state.phase != Phase::kBring && state.placed && state.takeOut;
			if (!state.lowering) {
				logs::debug("The hands let the {} go", KindName(state.kind));
				ItemFalls(kLetGoSpeed);
			}
			state.over = {};
			state.change = {};
			LeaveEyes();
			SetPhase(Phase::kRelease);
		}

		// the hands put it away: a book is closed first, a letter lying on its face turned back
		void CloseWithClips()
		{
			auto& turn = state.turn;
			turn.dir = 0;
			turn.queued = 0;
			turn.show = false;
			turn.leaf = State::Leaf::kBook;  // (both its sides have what lies under them)
			state.clipStop = -1.0f;
			CheckTaken();
			if (FallsWhenDone() && (state.kind == Kind::kNote || state.phase == Phase::kBring)) {
				LetGo();
				return;
			}
			if (!state.fromWorld && state.now.item.shown < 0.5f) {
				// still in the pocket
				LeaveEyes();
				SetPhase(Phase::kRelease);
				return;
			}
			if (state.kind == Kind::kBook && state.now.item.cover <= 0.02f) {
				BeginStow();
				return;
			}
			if (state.kind == Kind::kBook) {
				PlayClip(Clips::bookClose, state.fromWorld && state.falls ? kRateCloseDrop : 1.0f, AnimClips::CoverTime(Clips::bookClose, state.now.item.cover));
			} else {
				auto& over = state.over;
				if (over.dir != 0 && !over.done) {
					over.to = TwoSided() ? over.to : state.page;
					over.ready = true;
				}
			}
			SetPhase(Phase::kClose);
		}

		void BeginClose()
		{
			RestoreControls(false);  // (you may look round already)
			flipRequested = 0;
			pageRequested = 0;
			state.closeAsked = false;
			state.zoom.want = 1.0f;
			CloseWithClips();
		}

		void BeginStow()
		{
			CheckTaken();
			if (FallsWhenDone()) {
				LetGo();
				return;
			}
			if (state.fromWorld && state.worldModel) {
				state.worldPose = state.worldModel->world;  // (something may have pushed it meanwhile)
			}
			if (!state.fromWorld) {
				PlayClip(state.kind == Kind::kBook ? Clips::bookIn : NoteInClip(), 1.0f);
			}
			if (state.kind == Kind::kNote) {
				PlaySound("ITMNoteClose");
			}
			LeaveEyes();
			SetPhase(Phase::kStow);
		}

		// Actor::DropObject. Not CommonLib's: it calls the game's function like a plain one, but a member function that gives
		// back a handle takes the actor first and the place for the handle second. Swapped, the game crashes.
		void DropItem(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_item, RE::ExtraDataList* a_extra, const NiPoint3& a_where, const NiPoint3& a_angle)
		{
			using Drop_t = RE::ObjectRefHandle*(RE::Actor*, RE::ObjectRefHandle*, const RE::TESBoundObject*, RE::ExtraDataList*, std::int32_t, const NiPoint3*,
				const NiPoint3*);
			const std::size_t   index = REL::Module::IsVR() ? 0xCD : 0xCB;
			const auto          vtable = *reinterpret_cast<Drop_t***>(a_player);
			RE::ObjectRefHandle dropped;
			vtable[index](a_player, &dropped, a_item, a_extra, 1, &a_where, &a_angle);
			logs::info("Dropped: {}", dropped.get() ? "it lies in the world" : "the game made no reference");
		}

		float Health()
		{
			const auto player = Player();
			return player ? player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
		}

		// Struck by a weapon, an arrow or a fist, or hit by anything else that took health. The game reports spells and effects
		// that only touch the player too: the item stays in the hands then. The health may go down a moment before or after the report.
		bool HurtByHit(float a_delta)
		{
			const float health = Health();
			auto&       hurt = state.hurt;
			const int   hit = hitRequested.exchange(kNoHit);
			if (hit != kNoHit) {
				hurt.wait = kHitWait;
			}
			const float before = std::ranges::max(hurt.recent);
			hurt.recent[hurt.next] = health;
			hurt.next = (hurt.next + 1) % hurt.recent.size();
			if (hurt.wait <= 0.0f) {
				return false;
			}
			if (hit == kStruck) {
				logs::info("Struck while reading ({:.1f} health lost so far)", std::max(before - health, 0.0f));
				hurt.wait = 0.0f;
				return true;
			}
			if (health < before - 0.5f) {
				logs::info("Hit while reading: {:.1f} health lost", before - health);
				hurt.wait = 0.0f;
				return true;
			}
			hurt.wait -= a_delta;
			if (hurt.wait <= 0.0f) {
				logs::info("Hit while reading without losing health: the {} stays in the hands", KindName(state.kind));
			}
			return false;
		}

		// something is in the hands, or on its way in or out
		bool InHand()
		{
			return !state.dropped && state.phase >= Phase::kBring && state.phase <= Phase::kStow && ItemVisible();
		}

		bool KnockedDown()
		{
			const auto player = Player();
			return player && (player->IsDead() || player->IsInRagdollState() || player->IsInKillMove());
		}

		// The spell is learned the way the game does it: its own function teaches it, and says if the tome is used up. Who takes
		// it from the inventory then, that function or the menu that asked it, is seen by what is left. (Mods that keep the tomes
		// say it isn't used up.)
		// a_tutor: Spell Tutor has the last word on it, its own way
		void Learn(RE::TESObjectBOOK* a_book, RE::SpellItem* a_spell, bool a_tutor = false)
		{
			const auto player = Player();
			const int  before = player && a_book ? player->GetItemCount(a_book) : 0;
			if (before <= 0) {
				logs::warn("The tome isn't carried any more: nothing is learned from it");
				return;
			}
			const bool used = readBook(a_book, player);
			const bool knows = player->HasSpell(a_spell);
			if (a_tutor && used && knows) {
				SpellTutor::Ask(a_book, a_spell, before, false);
				return;
			}
			int left = player->GetItemCount(a_book);
			if (used && knows && left >= before) {
				player->RemoveItem(a_book, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				left = player->GetItemCount(a_book);
			}
			logs::info("{}: {} {}; the tome is {} ({} left)", BookName(a_book), a_spell->GetName(), knows ? "learned" : "not learned (another mod?)", used ? "used up" : "kept", left);
		}

		void LearnTome()
		{
			if (!state.tome.spell || std::exchange(state.tome.learned, true)) {
				return;
			}
			if (std::exchange(state.hudHidden, false)) {
				HideHud(false);  // (it says what was learned)
			}
			if (state.tome.lesson == Lesson::kNone) {
				Learn(state.pending.book, state.tome.spell);
			}
		}

		// ---- a spell tome that has to be studied ----

		void SetLesson(Lesson a_lesson)
		{
			state.tome.lesson = a_lesson;
			state.tome.lessonTime = 0.0f;
		}

		void FloatTome()
		{
			PlayClip(Clips::tomeFloat, 1.0f);
			SetPhase(Phase::kFloat);
		}

		// a_hours since the study began
		void PassTime(float a_hours)
		{
			const auto calendar = RE::Calendar::GetSingleton();
			if (calendar && calendar->gameHour && a_hours > state.tome.passed) {
				calendar->gameHour->value += a_hours - std::exchange(state.tome.passed, a_hours);
			}
		}

		// Immersive Spell Learning (or whoever Don't Eat Spell Tomes tells) has the word
		void AskLearning(RE::TESObjectBOOK* a_book, RE::SpellItem* a_spell, bool a_shown)
		{
			SpellLearning::Ask(a_book, a_spell, a_shown, [a_book] { readBook(a_book, Player()); });
		}

		void HearAnswer(const SpellTutor::Answer& a_answer)
		{
			auto& tome = state.tome;
			if (a_answer.learned) {
				tome.known = tome.known < 0.0f ? tome.known : 1.0f;
			} else if (!a_answer.studied) {
				SetLesson(Lesson::kLeft);
				return;
			} else if (a_answer.kept) {
				tome.known = a_answer.known;
			}
			SetLesson(a_answer.learned ? (a_answer.kept ? Lesson::kKept : Lesson::kLearned) : !a_answer.kept ? Lesson::kLost : a_answer.known >= 0.0f ? Lesson::kPartly : Lesson::kFailed);
			if (tome.lesson == Lesson::kLearned) {
				FloatTome();
			}
		}

		// The study is over. The game teaches the spell and uses the tome up, and Spell Tutor says whether it stays that way.
		void AskTutor()
		{
			const auto player = Player();
			const auto book = state.pending.book;
			const int  before = player ? player->GetItemCount(book) : 0;
			if (before <= 0) {
				logs::warn("The tome isn't carried any more: nothing is learned from it");
				state.closeAsked = true;
				return;
			}
			if (std::exchange(state.hudHidden, false)) {
				HideHud(false);  // (it says what came of it)
			}
			SetLesson(Lesson::kAsked);
			state.pending.extra = nullptr;  // (a tome that is given back is a new item, this one's data is gone)
			if (state.tome.asksFirst) {
				AskLearning(book, state.tome.spell, true);
				return;
			}
			const bool used = readBook(book, player);
			if (const bool knows = player->HasSpell(state.tome.spell); used && knows) {
				SpellTutor::Ask(book, state.tome.spell, before, true);
			} else {
				logs::info("{}: {} without Spell Tutor (another mod?)", BookName(book), knows ? "learned" : "not learned");
				HearAnswer({ knows, player->GetItemCount(book) >= before, -1.0f });
			}
		}

		void UpdatePage(float a_delta);

		// open in the hands
		void UpdateLesson(float a_delta)
		{
			auto& tome = state.tome;
			auto& turn = state.turn;
			tome.lessonTime += a_delta * Speed();
			UpdatePage(a_delta);
			const bool still = turn.dir == 0 && turn.leaf != State::Leaf::kTurning && !turn.show;
			switch (tome.lesson) {
			case Lesson::kStudied:
				{
					const float into = tome.lessonTime - kTomeShines;
					if (tome.studyTime > 0.0f) {
						PassTime(tome.hours * Clamp01(into / tome.studyTime));
						tome.leafIn = still ? tome.leafIn - a_delta * Speed() : kStudyLeafRest;
						if (still && into >= 0.0f && tome.leafIn <= 0.0f && into < tome.studyTime - kLeafTime) {
							turn.queued = 1;
						}
					}
					if (into >= tome.studyTime && still && turn.queued == 0) {
						AskTutor();
					}
				}
				break;
			case Lesson::kAsked:
				if (!tome.asksFirst) {
					if (const auto answer = SpellTutor::Answered()) {
						HearAnswer(*answer);
					}
					break;
				}
				// (the time passes: pages turn, the mod itself moves the clock)
				tome.leafIn = still ? tome.leafIn - a_delta * Speed() : kStudyLeafRest;
				if (still && turn.queued == 0) {
					if (const auto answer = SpellLearning::Answered()) {
						HearAnswer(*answer);
						DisableControls();  // (its script has just switched them on)
					} else if (SpellLearning::Studying() && tome.leafIn <= 0.0f) {
						turn.queued = 1;
					}
				}
				break;
			case Lesson::kLost:
				if (tome.lessonTime >= kLessonSeen) {
					Tome::Spoil();
					FloatTome();
				}
				break;
			default:
				if (tome.lessonTime >= kLessonSeen || tome.lesson == Lesson::kLeft) {
					state.closeAsked = true;
				}
				break;
			}
		}

		// how bright a tome shines that is studied
		float LessonLight(float a_delta)
		{
			auto&       tome = state.tome;
			const float t = tome.lessonTime;
			tome.knownSeen = Toward(tome.knownSeen, std::max(tome.known, 0.0f), a_delta * 0.6f);
			const float much = tome.known < 0.0f ? 1.0f : std::lerp(kLightLeast, 1.0f, tome.knownSeen);
			switch (tome.lesson) {
			case Lesson::kFailed:
			case Lesson::kLost:
				return much * Clamp01(1.0f - t / kLightDies) * (0.55f + 0.45f * std::sin(t * 23.0f) * std::sin(t * 9.0f + 1.2f));
			case Lesson::kNone:
				return 1.0f;
			default:
				return much;
			}
		}

		// the light and how much of the book is gone
		void UpdateTome(float a_delta)
		{
			auto& tome = state.tome;
			if (!tome.spell) {
				return;
			}
			const bool  out = state.phase >= Phase::kBring && state.phase != Phase::kRelease && !state.dropped;
			const float open = out && state.placed ? Smooth((state.now.item.cover - 0.08f) / 0.75f) : 0.0f;
			const float gone = tome.learned ? 1.0f : state.phase == Phase::kFloat ? Clamp01((state.clipNow.time - kTomeFallsFrom) / kTomeFalls) : 0.0f;
			Tome::Set(gone >= 0.95f ? 0.0f : open * LessonLight(a_delta), gone);
			if (!state.leaving && Up() && state.now.item.cover > 0.3f) {
				tome.wide = std::min(tome.wide + a_delta / kTomeViewTime, 1.0f);
			}
		}

		// hit while reading: the item falls from the hands, the fists (or weapons) come up
		void Drop()
		{
			const auto settings = Settings::Copy();
			const auto player = Player();
			TellScripts(true);
			const bool floats = state.phase == Phase::kFloat || state.tome.lesson == Lesson::kLost;
			if (state.tome.lesson == Lesson::kLost) {
				Tome::Spoil();
			}
			logs::info("{}", floats ? std::string("The tome falls apart at once") : std::format("The {} falls from the hands", KindName(state.kind)));
			if (floats) {
				Tome::Set(1.0f, 0.01f);
			}
			Tome::Let();
			Hints::Hide();
			BookLight::Let();
			state.light = {};
			WholeBody();
			HideBody(false);
			const auto where = state.placed ? state.itemPoint : EyePoint() + BodyFrame(EyePoint()).forward * 20.0f;
			const NiPoint3 angle = state.placed && state.takeOut ? AnglesOf(state.takeOut->world.rotate) : NiPoint3{ 0.0f, 0.0f, player ? player->data.angle.z : 0.0f };
			CheckTaken();
			if (state.fromWorld) {
				ItemFalls(kKnockedSpeed);
			} else if (state.pending.book && player && !floats && !Undecided() && Carried(state.pending.book)) {
				RE::ExtraDataList* extra = state.fromInventory || state.carried ? state.pending.extra : nullptr;
				if (extra && extra->HasQuestObjectAlias()) {
					logs::info("A quest item: it stays in the inventory");
				} else {
					DropItem(player, state.pending.book, extra, where, angle);
				}
			}
			state.worldModel.reset();
			state.fromWorld = false;
			ReleaseBody();
			EndGameFirst();
			if (!state.handed.on) {
				Paper::Drop();
				if (!floats) {
					Detach(state.takeOut);
				}
				Detach(state.second);
				state.takeOut.reset();
				state.second.reset();
				state.shapes = {};
			}
			state.dropped = true;
			state.turn = {};
			state.over = {};
			state.change = {};
			RestoreControls();
			if (state.hudHidden) {
				HideHud(false);
				state.hudHidden = false;
			}
			if (BackToFirstPerson()) {
				GoFirst(kHandOverDropTime);
				state.startedFirst = false;
				state.view = 0.0f;
				state.viewMove.Set(0.0f);
			} else {
				Camera::End(kDropCameraTime);
			}
			state.eyeWanted = false;
			if (settings.readyWeapons && player && !KnockedDown() && !state.seated) {  // (sitting: you get up first)
				player->DrawWeaponMagicHands(true);
			}
			SetPhase(Phase::kRelease);
		}

		// ---- a book's page turned by the hand ----

		bool HasSpread(int a_dir)
		{
			const int next = state.page + a_dir * 2;
			return next >= 0 && next < PageCount();
		}

		void StartPage(int a_dir)
		{
			if (!state.tome.spell && !HasSpread(a_dir)) {
				logs::debug("No page to turn to {} (page {} of {})", a_dir > 0 ? "forward" : "back", state.page + 1, PageCount());
				return;
			}
			const auto& clip = a_dir > 0 ? Clips::bookNext : Clips::bookPrev;
			PlayClip(clip, 1.0f, TurningPage() ? std::max(clip.turnAt - kPageAgainFrom, 0.0f) : 0.0f);
			state.clipStop = clip.turnAt;  // the fingers wait there for the pages
			auto& turn = state.turn;
			turn.dir = a_dir;
			turn.from = state.page;
			turn.to = state.tome.spell ? state.page : state.page + a_dir * 2;  // (a tome's pages are all the same)
			turn.waited = 0.0f;
		}

		// the pages the turning one uncovers are drawn
		bool NextDrawn()
		{
			bool drawn = true;
			for (int i = 0; i < 2; ++i) {
				drawn = Pages::Show(state.turn.to + i) != nullptr && drawn;
			}
			return drawn;
		}

		void UpdatePage(float a_delta)
		{
			using Leaf = State::Leaf;
			auto& turn = state.turn;
			if (turn.leaf == Leaf::kTurning && turn.leafOver) {
				turn.leaf = Leaf::kStill;
			}
			if (const int dir = pageRequested.exchange(0); dir != 0) {
				turn.queued = dir;
			}
			if (turn.dir != 0) {
				const float t = state.clipNow.time - state.clipNow.clip->turnAt;
				if (state.clipStop >= 0.0f && !turn.show) {
					const bool drawn = state.tome.spell || NextDrawn();
					if (t >= -0.001f) {
						turn.waited += a_delta;
						if (drawn || turn.waited > kPicturesWait) {
							if (!drawn) {
								logs::warn("The next pages weren't drawn in time");
							}
							turn.show = true;  // (the next pose)
						}
					}
				} else if (!turn.show && turn.leafOver && (ClipOver() || (turn.queued != 0 && t >= kLeafTime + 0.05f))) {
					turn.dir = 0;
				}
			}
			if (turn.dir == 0) {
				if (turn.queued != 0) {
					StartPage(std::exchange(turn.queued, 0));
				}
				if (turn.dir == 0 && !Playing(Clips::bookRead) && ClipOver()) {
					PlayClip(Clips::bookRead, 1.0f);
				}
			}
		}

		// ---- a light spell over the page ----

		const Clips::Clip& LightClip()
		{
			return state.kind == Kind::kBook ? Clips::bookLight : state.metrics.wide ? Clips::mapLight : state.flipped ? Clips::noteLightBack : Clips::noteLight;
		}

		const Clips::Clip& ReadClip() { return state.kind == Kind::kBook ? Clips::bookRead : state.flipped ? Clips::noteBack : NoteReadClip(); }

		// the hands have nothing else to do
		bool HandsFree()
		{
			return state.phase == Phase::kReading && !state.closeAsked && !Lighting() && state.turn.dir == 0 && !state.turn.show && state.turn.leaf != State::Leaf::kTurning &&
			       state.over.dir == 0 && state.change.dir == 0 && state.gripTime >= 1.0f;
		}

		void LookForLight(float a_delta)
		{
			constexpr float kEvery = 1.0f;
			auto&           light = state.light;
			if ((light.lookIn -= a_delta) > 0.0f) {
				return;
			}
			light.lookIn = kEvery;
			const auto* spell = Settings::One(&Settings::Values::lightSpell) && !state.tome.spell && !LightClip().frames.empty() ? BookLight::Known() : nullptr;
			if (spell && !light.spell) {
				logs::debug("A light spell for the page: {} ({:08X})", spell->GetName(), spell->GetFormID());
			}
			light.spell = spell;
			light.on = light.on && spell;
		}

		// True: the hand is at it, the pages wait.
		bool UpdateLight()
		{
			auto& light = state.light;
			if (lightRequested.exchange(false)) {
				light.queued = !light.queued;
			}
			if (Lighting() && ClipOver()) {
				PlayClip(ReadClip(), 1.0f);
			}
			if (light.queued && light.on) {
				light.queued = false;
				light.on = false;
				logs::debug("The light is put out");
			} else if (light.queued && HandsFree()) {
				light.queued = false;
				if (light.spell) {
					BookLight::Begin(light.spell);
					light.comes = true;
					PlayClip(LightClip(), 1.0f);
				}
			}
			return Lighting();
		}

		// what is seen of it: in the hand while that gathers it and passes over the page, then over the page
		void ShowLight()
		{
			if (!BookLight::Busy()) {
				return;
			}
			constexpr float kKindles = 12.0f / Clips::kFps;  // (seconds in the clips: the palm is up; the hand is over the page; it goes back)
			constexpr float kLights = 33.0f / Clips::kFps;
			constexpr float kLeaves = 58.0f / Clips::kFps;
			constexpr float kGone = 68.0f / Clips::kFps;
			auto&           light = state.light;
			const bool      reading = state.phase == Phase::kReading && !state.dropped;
			const float     at = state.clipNow.time;
			float           hand = 0.0f;
			if (reading && Lighting()) {
				hand = Smooth((at - kKindles) / 0.3f) * (1.0f - Smooth((at - kLeaves) / (kGone - kLeaves)));
				if (at >= kLights && light.comes) {
					light.comes = false;
					light.on = true;
				}
			}
			if (!reading || state.leaving || state.closeAsked) {
				light.on = false;
			}
			BookLight::Set(hand, light.on ? 1.0f : 0.0f);
		}

		// ---- a letter turned over by the hands ----

		// a_to: the page on its other side
		void StartOver(int a_dir, int a_to, float a_rate)
		{
			auto& over = state.over;
			over = {};
			over.dir = a_dir;
			over.to = a_to;
			state.otherPage = a_to;  // (it is written on the side that comes round)
			PlayClip(state.flipped ? Clips::noteUnflip : Clips::noteFlip, a_rate);
			PlaySound("ITMNotePageTurn");
		}

		void UpdateOver(float a_delta)
		{
			auto& over = state.over;
			if (over.dir == 0 || !state.clipNow.clip) {
				return;
			}
			if (!over.ready) {
				over.waited += a_delta;
				over.ready = Pages::Show(over.to) != nullptr || over.waited > kPicturesWait;
			}
			// nearly edge-on and the other side isn't there yet: the letter waits
			state.clipStop = !over.ready && !over.done && state.sheetSide < 0.15f ? state.clipNow.time : -1.0f;
			if (ClipOver()) {
				if (!over.done) {
					ShowOtherSide();
				}
				over = {};
				state.flipped = !state.flipped;
				PlayClip(state.flipped ? Clips::noteBack : Clips::noteRead, 1.0f);
			}
		}

		// the pages of the sheet behind: the next one's, on the last sheet those of the one before
		void UpdateSecond(float a_delta)
		{
			const int count = PageCount();
			if (!state.second && !state.secondTried && count > 2 && TwoSided() && !state.picture && !Clips::noteNext.frames.empty() && !Clips::noteNextBack.frames.empty() &&
				Settings::One(&Settings::Values::flipNotes)) {
				state.secondTried = true;
				state.second = LoadModel(state.modelPath.c_str());
				if (state.second && !PrepareSheet(state.second.get(), 2)) {
					state.second.reset();
				}
				logs::debug("{} pages: {}", count, state.second ? "another sheet behind the first" : "no second sheet");
			}
			if (!state.second || state.change.dir != 0) {
				return;
			}
			state.secondWith = std::min(state.secondWith + a_delta / kSheetCalm, 1.0f);
			const int sheet = state.page / 2;
			const int next = (sheet + 1) * 2;
			state.secondPages = next < count ? std::array{ next, next + 1 } : std::array{ sheet * 2 - 1, sheet * 2 - 2 };
		}

		void SwapSheets()
		{
			std::swap(state.takeOut, state.second);
			std::swap(state.shapes[0], state.shapes[2]);
			std::swap(state.shapes[1], state.shapes[3]);
		}

		// the page key at the end of a sheet: a_to is on another one
		void StartChange(int a_dir, int a_to)
		{
			auto& change = state.change;
			change = {};
			change.dir = a_dir;
			change.to = a_to;
			const auto& clip = a_dir > 0 ? (state.flipped ? Clips::noteNextBack : Clips::noteNext) : (state.flipped ? Clips::notePrevBack : Clips::notePrev);
			// the free hand at both ends of what it does, on the side it is now
			static AnimClips::Pose pose;  // (big: not on the stack)
			for (int i = 0; i < 2; ++i) {
				const float     at = i == 0 ? clip.takeAt : clip.letAt;
				const float     time = a_dir > 0 ? at : clip.duration - at;
				AnimClips::Item item;
				AnimClips::Sample(clip, time, pose);
				AnimClips::Sample(clip, time, item);
				AnimClips::Grip(pose, item, state.leftHand, 1.0f);
				change.at[i] = item.hands[FreeHand()];
			}
			if (a_dir > 0) {
				// the one read is drawn off, the one behind is the letter from here on
				SwapSheets();
				state.secondPages = { state.page, state.page ^ 1 };
				state.page = a_to;
				state.otherPage = a_to ^ 1;
				change.ready = true;
			} else {
				state.secondPages = { a_to, a_to ^ 1 };
			}
			state.secondWith = 0.0f;
			PlayClip(clip, 1.0f);
			PlaySound("ITMNotePageTurn");
			logs::debug("The {} hand takes the {} sheet: page {} of {}", state.leftHand ? "right" : "left", a_dir > 0 ? "next" : "last", a_to + 1, PageCount());
		}

		void UpdateChange(float a_delta)
		{
			auto& change = state.change;
			if (change.dir == 0 || !state.clipNow.clip) {
				return;
			}
			if (!change.ready) {
				change.waited += a_delta;
				change.ready = Pages::Show(change.to) != nullptr || change.waited > kPicturesWait;
			}
			// (back: the sheet isn't drawn out from behind before its text is there)
			state.clipStop = change.ready ? -1.0f : state.clipNow.clip->duration - state.clipNow.clip->letAt - kSheetSettles;
			if (ClipOver()) {
				if (change.dir < 0) {
					SwapSheets();
					state.secondPages = { state.page, state.page ^ 1 };
					state.page = change.to;
					state.otherPage = change.to ^ 1;
				}
				change = {};
				PlayClip(state.flipped ? Clips::noteBack : Clips::noteRead, 1.0f);
			}
		}

		// The page key while a letter is read: its next page is on its other side. Nothing before the first, nothing after the last.
		void TurnLetter(int a_dir)
		{
			const int count = PageCount();
			const int next = state.page + a_dir;
			if (state.metrics.wide || state.over.dir != 0 || state.change.dir != 0 || next < 0 || next >= count) {
				return;
			}
			if (state.second && next / 2 != state.page / 2) {
				StartChange(a_dir, next);
				return;
			}
			if (Settings::One(&Settings::Values::flipNotes)) {
				StartOver(a_dir, next, 1.0f);
			} else {
				state.page = next;
				PlaySound("ITMNotePageTurn");
			}
		}

		// the change grip key: the letter goes into the other hand
		void ChangeGrip()
		{
			if (state.metrics.wide) {
				return;  // (both have it)
			}
			state.leftHand = !state.leftHand;
			state.gripTime = 0.0f;
			PlaySound("ITMNotePageTurn");
			logs::info("The letter goes into the {} hand", state.leftHand ? "left" : "right");
			{
				std::scoped_lock guard(Settings::Lock());
				Settings::Get().leftHand = state.leftHand;
			}
			Settings::Save();
		}

		// ---- closer ----

		void UpdateZoom(float a_delta, int a_mouseX, int a_mouseY)
		{
			auto&       zoom = state.zoom;
			const bool  reading = Held() && !state.leaving;
			const float step = std::min(a_delta, 0.05f);
			const int   notches = wheel.exchange(0);
			if (reading) {
				zoom.want *= std::pow(kZoomNotch, static_cast<float>(notches)) * std::exp((triggers[1] - triggers[0]) * kZoomHeld * step);
			} else {
				zoom.want = 1.0f;
			}
			zoom.want = std::clamp(zoom.want, 1.0f, kZoomMost);
			const float follow = 1.0f - std::exp(-kZoomFollow * step);
			zoom.now = std::exp(std::lerp(std::log(zoom.now), std::log(zoom.want), follow));
			if (std::abs(zoom.now - zoom.want) < 0.0005f) {
				zoom.now = zoom.want;
			}
			// the view over the item: as far as there is some of it out of sight
			const float seen = zoom.seen / std::max(BodyScale(), 0.01f);
			if (reading && zoom.want >= kZoomedIn) {
				const auto stick = [](float a_value) { return std::abs(a_value) > 0.15f ? a_value : 0.0f; };
				zoom.panX += (static_cast<float>(a_mouseX) * kPanMouse + stick(stickX) * kPanStick * step) * seen;
				zoom.panY += (static_cast<float>(-a_mouseY) * kPanMouse + stick(stickY) * kPanStick * step) * seen;
			}
			const bool  book = state.kind == Kind::kBook;
			const float half = book ? kBookPage * Clips::kFitBookScale : NoteHalf()[0];
			const float tall = book ? 11.0f * Clips::kFitBookScale : NoteHalf()[1];
			const float room = 1.0f - 1.0f / zoom.want;
			zoom.panX = std::clamp(zoom.panX, -half * room, half * room);
			zoom.panY = std::clamp(zoom.panY, -tall * room, tall * room);
			const float glide = 1.0f - std::exp(-14.0f * step);
			zoom.panXNow = std::lerp(zoom.panXNow, zoom.panX, glide);
			zoom.panYNow = std::lerp(zoom.panYNow, zoom.panY, glide);
		}

		// The view switch key while reading: the camera flies to the eyes (the game stays in 3rd person, the head is hidden:
		// no 1st person camera for other camera mods to take over) and back. A game camera that won't leave 1st person: the same
		// body, animations and view, placed from there.
		void UpdateViewSwitch(float a_delta)
		{
			const auto camera = RE::PlayerCamera::GetSingleton();
			if (state.thirdCheck >= 0.0f) {
				state.thirdCheck += a_delta;
				if (Camera::ThirdPersonCamera()) {
					state.thirdCheck = -1.0f;
				} else if (state.thirdCheck > kThirdWait) {
					// it stays in 1st person: the same reading animations and the same view all the same
					state.thirdCheck = -1.0f;
					logs::warn("The camera stayed in 1st person (another camera mod?): reading through the eyes from there");
					state.gameFirst = true;
					Camera::FromFirstPerson(true);
				} else if (camera && state.thirdCheck > kThirdAgain * static_cast<float>(state.thirdAsked + 1)) {
					++state.thirdAsked;
					ZoomOutABit();
					if (const auto& third = camera->GetRuntimeData().cameraStates[RE::CameraState::kThirdPerson]) {
						camera->SetState(third.get());
					}
				}
			}
			if (camera && !camera->IsInFirstPerson()) {
				EndGameFirst();  // (it went to 3rd person after all)
			}
			// the game went to its 1st person camera anyway (another mod's key?): back to 3rd person, the eyes' view
			if (camera && !state.gameFirst && !state.leaving && state.thirdCheck < 0.0f && Up() &&
				camera->IsInFirstPerson()) {
				camera->ForceThirdPerson();
				state.thirdCheck = 0.0f;
				state.thirdAsked = 0;
				if (!state.eyeWanted) {
					state.eyeWanted = true;
					if (!Camera::In()) {
						Camera::Begin(CameraTarget, kCameraTime);
					}
				}
				logs::info("The game went to 1st person while reading: back to 3rd person, reading on through the eyes");
			}
			// (always in 1st person: from over the shoulder on to the eyes)
			if (state.leaving || state.dropped || state.eyeWanted) {
				state.eyesIn = -1.0f;
			} else if (state.eyesIn >= 0.0f && (state.eyesIn -= a_delta) < 0.0f) {
				state.eyeWanted = true;
				state.viewMove.Go(1.0f, kForcedView);
			}
			// (a press while the item comes out waits for the reading)
			if (state.thirdCheck < 0.0f && Held() && !state.leaving && switchRequested.exchange(false)) {
				state.eyeWanted = !state.eyeWanted;
				if (!Camera::In()) {
					Camera::Begin(CameraTarget, kCameraTime);
				}
				logs::info("Reading on {}", state.eyeWanted ? "through the eyes" : "over the shoulder");
			}
			if (const float goal = state.eyeWanted ? 1.0f : 0.0f; state.viewMove.To() != goal) {
				state.viewMove.Go(goal, kViewSwitchTime);
			}
			state.viewMove.Step(a_delta);
			// the swap key (or the menu): over the other shoulder. Only where it can be seen
			if (shoulderRequested.exchange(false) && !state.eyeWanted && Held() && !state.leaving) {
				bool left = false;
				{
					std::scoped_lock guard(Settings::Lock());
					left = Settings::Get().leftShoulder = !Settings::Get().leftShoulder;
				}
				Settings::Save();
				logs::info("The camera goes over the {} shoulder", left ? "left" : "right");
			}
			if (const float goal = Settings::One(&Settings::Values::leftShoulder) ? -1.0f : 1.0f; state.shoulder.To() != goal && !state.leaving) {
				state.shoulder.Go(goal, kShoulderTime);
			}
			state.shoulder.Step(a_delta);
			state.view = std::clamp(state.viewMove.x, 0.0f, 1.0f);
			if (state.leaving && BackToFirstPerson()) {
				TurnBody();
				state.turnBack.Step(a_delta);
				if (state.phase == Phase::kRelease && state.bodyWeight <= kArmsDown && state.lookUp.To() != 0.0f) {
					HideBody(true);
					state.lookUp.Go(0.0f, kLookBackTime);
				}
			}
			state.lookUp.Step(a_delta);
		}

		// the item is out and in the hands
		bool BringDone() { return !state.fromWorld ? ClipOver() : state.clock * Speed() >= kBringTime; }

		void TakeItem();

		// the clips' part of the flow: taken out, opened, read, closed, put away
		void UpdateWithClips(float a_delta)
		{
			const float speed = Speed();
			if (Out() && !Undecided()) {
				if (takeRequested.exchange(false)) {
					TakeItem();
				}
				if (closeRequested.exchange(false)) {
					state.closeAsked = true;
				}
				if (state.closeAsked && !ToInventory()) {
					Leave();
				}
				// (a page in the air comes down first, an item from the world into the hands)
				if (state.closeAsked && !(state.phase == Phase::kBring && state.fromWorld && !FallsWhenDone()) && (state.turn.leaf != State::Leaf::kTurning || state.turn.leafOver) && !state.turn.show &&
					(!Lighting() || ClipOver())) {
					BeginClose();
					return;
				}
			}
			// (you go to the game's 1st person while the hands still put it away: there are no such hands there)
			if (state.leaving && (state.phase == Phase::kClose || state.phase == Phase::kStow) && !state.gameFirst && state.thirdCheck < 0.0f && FirstPersonView()) {
				logs::debug("The game's 1st person meanwhile: the {} is away at once", KindName(state.kind));
				Camera::Stop();
				CheckTaken();
				if (FallsWhenDone()) {
					LetGo(false);
				} else {
					SetPhase(Phase::kRelease);
				}
			}
			if (state.lowering && !state.gameFirst && state.thirdCheck < 0.0f && FirstPersonView()) {
				ItemFallsFromHand();
			}
			switch (state.phase) {
			case Phase::kBring:
				if (state.kind == Kind::kNote && !state.sounded && (state.fromWorld ? PathAmount() > 0.4f : Playing(NoteOutClip()) && state.clipNow.time >= kNoteOutShown)) {
					state.sounded = true;
					PlaySound("ITMNoteOpen");
				}
				if (!BringDone()) {
					break;
				}
				if (state.kind == Kind::kBook) {
					SetPhase(Phase::kClosed);
				} else {
					if (!Playing(NoteReadClip())) {
						PlayClip(NoteReadClip(), 1.0f);
					}
					SetPhase(Phase::kReading);
				}
				break;
			case Phase::kClosed:
				if (openRequested.exchange(false) || state.tome.spell) {
					PlayClip(Clips::bookOpen, 1.0f);
					SetPhase(Phase::kOpen);
				}
				break;
			case Phase::kOpen:
				if (!state.sounded && state.clipNow.time >= kCoverMoves) {
					state.sounded = true;
					PlaySound("ITMBookOpenSD");
				}
				if (ClipOver()) {
					PlayClip(Clips::bookRead, 1.0f);
					SetPhase(Phase::kReading);
				}
				break;
			case Phase::kReading:
				LookForLight(a_delta);
				if (state.tome.spell) {
					state.openTime = std::min(state.openTime + a_delta * speed, 1.0f);
					if (state.tome.lesson != Lesson::kNone) {
						UpdateLesson(a_delta);
					} else if (state.clock * speed >= kTomeShines) {
						FloatTome();
					}
				} else if (UpdateLight()) {
					state.openTime = std::min(state.openTime + a_delta * speed, 1.0f);
				} else if (state.kind == Kind::kNote) {
					// (one thing at a time: the hands turn it over or change)
					if (state.gripTime >= 1.0f) {
						if (state.over.dir == 0 && state.change.dir == 0) {
							if (const int dir = flipRequested.exchange(0); dir != 0) {
								TurnLetter(dir);
							}
						}
						if (state.over.dir == 0 && state.change.dir == 0 && gripRequested.exchange(false)) {
							ChangeGrip();
						}
					}
					UpdateOver(a_delta);
					UpdateChange(a_delta);
				} else {
					state.openTime = std::min(state.openTime + a_delta * speed, 1.0f);
					UpdatePage(a_delta);
				}
				break;
			case Phase::kClose:
				if (state.kind == Kind::kBook) {
					if (!state.sounded && state.now.item.cover < 0.25f) {
						state.sounded = true;
						PlaySound("ITMBookCloseSD");
					}
					if (ClipOver() || (FallsWhenDone() && state.now.item.cover <= kCoverShut)) {
						state.closedOnce = true;
						BeginStow();
					}
				} else {
					UpdateOver(a_delta);
					UpdateChange(a_delta);
					if (state.over.dir == 0 && state.change.dir == 0) {
						if (state.flipped) {
							StartOver(1, state.page, kRateFlipAway);
						} else {
							BeginStow();
						}
					}
				}
				break;
			case Phase::kStow:
				if (state.clock > 0.1f && !ItemVisible() && ToInventory()) {
					logs::debug("Put away: straight back to the inventory");
					Camera::Stop();
					Finish();
					return;
				}
				// (back in 1st person you don't wait for the empty hand)
				if (state.fromWorld ? state.clock * speed >= kStowTime : ClipOver() || (state.clock > 0.1f && !ItemVisible() && BackToFirstPerson())) {
					SetPhase(Phase::kRelease);
				}
				break;
			case Phase::kFloat:
				if (closeRequested.exchange(false)) {
					state.tome.hurry = true;
				}
				state.openTime = std::min(state.openTime + a_delta * speed, 1.0f);
				if (state.tome.hurry) {
					state.clipNow.rate = kHurry;
				}
				if (state.clipNow.time >= kTomeFallsFrom + kTomeFalls) {
					LearnTome();
				}
				if (state.tome.learned && state.clipNow.time >= kTomeBack) {
					if (!ToInventory()) {
						Leave();
					} else {
						logs::debug("Learned: straight back to the inventory");
						UpdateTome(a_delta);
						Camera::Stop();
						Finish();
						return;
					}
				}
				if (ClipOver()) {
					SetPhase(Phase::kRelease);
				}
				break;
			case Phase::kRelease:
				if (state.lowering && state.bodyWeight <= kLetGoAt) {
					ItemFallsFromHand();
				}
				if (state.bodyWeight <= 0.0f && (!Camera::Active() || (BackToFirstPerson() && state.turnBack.To() == 1.0f && !state.turnBack.Moving() && !state.lookUp.Moving()))) {
					Finish();
					return;
				}
				break;
			default:
				break;
			}
			state.gripTime = std::min(state.gripTime + a_delta * speed / kGripTime, 1.0f);
			UpdateTome(a_delta);
			UpdateGoingBack(a_delta);
			ShowLight();
			AdvanceClips(a_delta);
			UpdateWeights(a_delta);
		}

		// the Take key: a book lying in the world is picked up (stolen, if it is somebody's), else it is put away
		void TakeItem()
		{
			TellScripts(true);  // (picked up, it is another thing to them)
			const auto ref = state.pending.ref.get();
			const auto player = Player();
			if (state.fromWorld && ref && player && !ref->IsDisabled() && state.pending.book && state.pending.book->CanBeTaken()) {
				logs::info("Taken: {}", BookName(state.pending.book));
				player->PickUpObject(ref.get(), 1, false, true);
				CheckTaken();
			}
			state.closeAsked = true;
		}

		// Quests wait for the game to tell its scripts that a book is read (OnRead). It does that in the menu we never open, so we
		// do it: once it is open in the hands (some mods ask something about it then), at the latest before it is out of them.
		void TellScripts(bool a_now)
		{
			if (state.readTold || state.phase < Phase::kBring || state.readFrom == 0 || (!a_now && (state.phase < Phase::kReading || GetTickCount64() < state.readFrom + 600))) {
				return;
			}
			state.readTold = true;
			const auto book = state.pending.book;
			if (!book) {
				return;
			}
			// The mark "has been read" (it is in the item's description, and mods that take read books and open the others go by it) and a
			// skill book's lesson: the game's own way, should its opener have left that to the menu.
			if (!book->IsRead() && !book->TeachesSpell() && readBook) {
				readBook(book, Player());
				logs::info("Read: {:08X} is marked as read{}", book->GetFormID(), book->IsRead() ? "" : ": no, the game doesn't");
			}
			if (readHeard >= state.readFrom && readHeardOf == book->GetFormID()) {
				logs::info("Read: {:08X}, the game told its scripts itself", book->GetFormID());
			} else {
				ReadEvent::Tell(state.listeners);
			}
			// (in this order, as the game has it. Closed follows in any case, should the book be away already)
			BookEvents::Opened();
			ScholarsHabit::Opened(book);
		}

		// ... and that it is closed: it is put away, falls, is taken or the reading ends in some other way
		void TellClosed()
		{
			if (BookEvents::IsOpen() && (!Active() || !state.readTold || state.closeAsked || state.leaving || state.dropped || state.phase >= Phase::kClose)) {
				BookEvents::Closed();
				ScholarsHabit::Closed();
			}
		}

		// this book has just given its bonus: the page shines once
		void UpdateGlint()
		{
			const bool reading = state.phase == Phase::kReading && !state.closeAsked && !state.leaving && !state.dropped;
			if (ScholarsHabit::Earned() && reading && Settings::One(&Settings::Values::scholarsGlint)) {
				PageGlint::Begin();
			} else if (!reading) {
				PageGlint::Let();
			}
		}

		// ---- the control hints ----

		std::vector<std::uint32_t> MappedKeys(const RE::BSFixedString& a_event, RE::INPUT_DEVICE a_device, RE::ControlMap::InputContextID a_context)
		{
			std::vector<std::uint32_t> keys;
			const auto                 controls = RE::ControlMap::GetSingleton();
			if (const auto context = controls ? controls->controlMap[a_context] : nullptr) {
				for (const auto& mapping : context->deviceMappings[a_device]) {
					if (mapping.eventID == a_event && mapping.inputKey != 0xFF) {
						keys.push_back(mapping.inputKey);
					}
				}
			}
			return keys;
		}

		bool PlayStationButtons() { return Keys::PlayStation(static_cast<Keys::Pad>(Settings::One(&Settings::Values::padButtons))); }

		Pages::Key HintKey(int a_code)
		{
			if (a_code == Keys::kNone) {
				return {};
			}
			const bool playStation = PlayStationButtons();
			return { Keys::Name(a_code, playStation), Keys::Icon(a_code, playStation) };
		}

		// is one of these the gamepad button with this code?
		bool OnPad(const RE::BSFixedString& a_event, RE::ControlMap::InputContextID a_context, int a_code)
		{
			return std::ranges::any_of(MappedKeys(a_event, RE::INPUT_DEVICE::kGamepad, a_context), [&](std::uint32_t a_key) {
				return Keys::MappedCode(RE::INPUT_DEVICE::kGamepad, a_key) == a_code;
			});
		}

		// a control map of your own can have the pages on the triggers: they don't zoom then
		bool PagesOnTriggers(const RE::UserEvents& a_events)
		{
			using Context = RE::ControlMap::InputContextID;
			return std::ranges::any_of(std::array{ Keys::kPadLT, Keys::kPadRT }, [&](int a_code) {
				return OnPad(a_events.nextPage, Context::kBook, a_code) || OnPad(a_events.prevPage, Context::kBook, a_code);
			});
		}

		// a letter rather than an arrow, where there are both
		Pages::Key KeyFor(const RE::BSFixedString& a_event, RE::INPUT_DEVICE a_device, RE::ControlMap::InputContextID a_context)
		{
			Pages::Key best;
			for (const auto key : MappedKeys(a_event, a_device, a_context)) {
				const auto next = HintKey(Keys::MappedCode(a_device, key));
				if (next.name.empty()) {
					continue;  // (a stick, or nothing we know)
				}
				if (best.name.empty() || (next.name.size() == 1 && best.name.size() > 1)) {
					best = next;
				}
			}
			return best;
		}

		// Easy2Read's key is the game's own for something else (F: the view, as it comes)
		bool IsTextKey(RE::INPUT_DEVICE a_device, const RE::BSFixedString& a_event)
		{
			const auto key = EasyText::Key(a_device);
			const int  code = key ? Keys::Code(a_device, key) : Keys::kNone;
			return code != Keys::kNone && std::ranges::any_of(MappedKeys(a_event, a_device, RE::ControlMap::InputContextID::kGameplay),
											   [&](std::uint32_t a_key) { return Keys::MappedCode(a_device, a_key) == code; });
		}

		// The key for the light spell: the one for shouts (they can't be used meanwhile), where that turns the pages the jump key. Easy2Read's
		// own comes first.
		const RE::BSFixedString* LightKey(const RE::UserEvents& a_events, RE::INPUT_DEVICE a_device)
		{
			using Context = RE::ControlMap::InputContextID;
			for (const auto* event : { &a_events.shout, &a_events.jump }) {
				const auto keys = MappedKeys(*event, a_device, Context::kGameplay);
				const bool taken = std::ranges::any_of(std::array{ &a_events.nextPage, &a_events.prevPage }, [&](const auto* a_page) {
					return std::ranges::any_of(MappedKeys(*a_page, a_device, Context::kBook), [&](std::uint32_t a_key) { return std::ranges::contains(keys, a_key); });
				});
				if (!keys.empty() && !taken && !IsTextKey(a_device, *event)) {
					return event;
				}
			}
			return nullptr;
		}

		// Easy2Read's window over the book in the hands. It goes with the reading, and when another menu has the keys.
		void UpdateText()
		{
			const bool may = Active() && Held() && !state.leaving && !state.dropped && !state.closeAsked && !state.tome.spell && !TypingElsewhere();
			if (EasyText::IsOpen() && !may) {
				EasyText::Close();
			}
			if (!Active() || state.leaving || state.dropped) {
				textRequested = -1;
			}
			if (EasyText::IsOpen()) {
				if (textRequested.exchange(-1) == kCloseText) {
					EasyText::Close();
				}
				return;
			}
			if (!may) {
				return;
			}
			if (const int device = textRequested.exchange(-1); device >= 0 && device != kCloseText) {
				EasyText::Open(state.pending.book, state.pending.Text(), static_cast<RE::INPUT_DEVICE>(device));
			}
		}

		constexpr float kHintsEvery = 0.1f;

		void UpdateHints(float a_delta)
		{
			using Context = RE::ControlMap::InputContextID;
			const auto events = RE::UserEvents::GetSingleton();
			const bool on = Settings::One(&Settings::Values::showHints) && events && !state.dropped && Held() && !state.closeAsked && !state.tome.spell;
			state.hintsIn -= a_delta;
			if (on && state.hintsIn <= 0.0f) {
				state.hintsIn = kHintsEvery;
				const bool                pad = gamepad;
				const auto                device = pad ? RE::INPUT_DEVICE::kGamepad : RE::INPUT_DEVICE::kKeyboard;
				std::vector<Pages::Hint>  hints;
				const auto                add = [&](std::initializer_list<Pages::Key> a_keys, const char* a_text) {
                    Pages::Hint hint{ {}, a_text, {} };
                    for (const auto& key : a_keys) {
                        if (!key.name.empty()) {
                            hint.keys.push_back(key);
                        }
                    }
                    if (!hint.keys.empty()) {
                        hints.push_back(std::move(hint));
                    }
				};
				const auto easy = EasyText::Key(device);
				const auto textKey = easy ? HintKey(Keys::Code(device, easy)) : Pages::Key{};
				if (EasyText::IsOpen()) {
					Pages::Key scroll{ "Mouse wheel", "Wheel" };
					if (pad) {
						scroll = { "RS", PlayStationButtons() ? "PS3_RS" : "360_RS" };
					}
					add({ scroll }, "Scroll");
					add({ textKey }, "Close the text");
					Hints::Set(hints);
					Hints::Fade(on, a_delta);
					return;
				}
				// (the hint added last has the same key as the text: see TextKey)
				const auto held = [&](const RE::BSFixedString& a_event) {
					if (!hints.empty() && IsTextKey(device, a_event)) {
						hints.back().more = "(hold)";
					}
				};
				const auto back = KeyFor(events->prevPage, device, Context::kBook);
				const auto next = KeyFor(events->nextPage, device, Context::kBook);
				if (state.phase == Phase::kClosed) {
					add({ next }, "Open the book");
				} else if (PageCount() > (state.kind == Kind::kBook ? 2 : 1)) {
					add({ back, next }, state.kind == Kind::kNote && Settings::One(&Settings::Values::flipNotes) ? "Turn over" : "Turn the page");
				}
				if (state.kind == Kind::kNote && !state.metrics.wide) {
					add({ KeyFor(events->readyWeapon, device, Context::kGameplay) }, "Change grip");
					held(events->readyWeapon);
				}
				if (pad) {
					if (!PagesOnTriggers(*events)) {
						add({ HintKey(Keys::kPadLT), HintKey(Keys::kPadRT) }, "Zoom");
					}
				} else {
					add({ { "Mouse wheel", "Wheel" } }, "Zoom");
				}
				if (state.zoom.want >= kZoomedIn) {
					Pages::Key look{ "Mouse", "MouseMove" };
					if (pad) {
						look = { "RS", PlayStationButtons() ? "PS3_RS" : "360_RS" };
					}
					add({ look }, "Look over the page");
				}
				if (state.light.spell && state.phase == Phase::kReading) {
					if (const auto* key = LightKey(*events, device)) {
						add({ KeyFor(*key, device, Context::kGameplay) }, state.light.on ? "Put out the light" : "Light the page");
					}
				}
				add({ textKey }, "Show the text");
				add({ KeyFor(events->togglePOV, device, Context::kGameplay) }, "1st / 3rd person");
				held(events->togglePOV);
				if (!state.eyeWanted) {
					add({ KeyFor(events->sneak, device, Context::kGameplay) }, "Swap shoulder");
					held(events->sneak);
				}
				if (const auto ref = state.pending.ref.get(); state.fromWorld && ref && state.pending.book && state.pending.book->CanBeTaken()) {
					add({ KeyFor(events->activate, device, Context::kGameplay) }, ref->IsCrimeToActivate() ? "Steal" : "Take");
					held(events->activate);
				}
				auto away = pad ? KeyFor(events->cancel, device, Context::kMenuMode) : HintKey(0x0F);
				if (away.name.empty()) {
					away = HintKey(Keys::kPadB);
				}
				add({ away }, !state.fromWorld ? "Put away" : FallsWhenDone() ? "Drop" : "Put back");
				Hints::Set(hints);
			}
			Hints::Fade(on, a_delta);
		}

		// A mod that takes books instead of reading them may do so only once the reading has begun: it sends the Book Menu away, or
		// the item is gone from its place before the hands have it. (What has scripts of its own may be taken by its quest: that is
		// read on.) True: nothing was taken out yet, it is over
		bool NotReadAfterAll()
		{
			const bool hidden = bookMenuHidden.exchange(false);
			const auto ref = state.pending.ref.get();
			const bool waiting = state.phase == Phase::kWaitInventory || state.phase == Phase::kSheathe;
			const bool world = waiting ? static_cast<bool>(state.pending.ref) : state.fromWorld;
			if (!world || state.closeAsked || state.leaving || state.dropped) {
				return false;
			}
			const bool taken = !state.scripted && (waiting || state.phase == Phase::kBring) && (!ref || ref->IsDisabled() || ref->IsDeleted());
			if (!taken && !hidden) {
				return false;
			}
			logs::info("{} isn't read after all: another mod {}", BookName(state.pending.book), taken ? "took it" : "closed it");
			if (waiting) {
				state = {};
				return true;
			}
			CheckTaken();
			state.closeAsked = true;
			return false;
		}

		void Update(float a_delta)
		{
			frameDelta = a_delta;
			if (abortRequested.exchange(false) && Active()) {
				logs::info("Reading dropped (loading screen)");
				if (state.phase == Phase::kFloat) {
					LearnTome();
				}
				Camera::Stop();
				Finish();
				Tome::Drop();
				return;
			}
			if (!Active()) {
				otherUi.before.clear();
				mouseX = 0;
				mouseY = 0;
				hitRequested = kNoHit;
				switchRequested = false;
				shoulderRequested = false;
				flipRequested = 0;
				pageRequested = 0;
				openRequested = false;
				gripRequested = false;
				closeRequested = false;
				takeRequested = false;
				wheel = 0;
				return;
			}
			if (state.toSet) {
				Tome::Drop();  // (the last one's specks: the pictures are the pages' now)
				Pages::Open(std::move(*state.toSet));
				state.toSet.reset();
			}
			state.clock += a_delta;
			state.paperTime += a_delta;
			if (state.hudHidden) {
				HideHud(!TypingElsewhere() && !CoveringMenuOpen());
			}
			UpdateMenuOver();
			if (state.feetHeld && !FeetStill()) {
				RestoreControls();  // (it has left the hands)
			}
			HoldFeet();
			WatchFeet(a_delta);
			if (state.phase != Phase::kWaitInventory && state.phase != Phase::kSheathe) {
				UpdateSeat(a_delta, false);
			}
			const bool hurt = HurtByHit(a_delta) && Settings::One(&Settings::Values::dropWhenHit);
			if (state.phase == Phase::kFloat && (hurt || KnockedDown())) {
				LearnTome();
				Drop();
				return;
			}
			if (hurt && !Undecided()) {
				if (InHand()) {
					Drop();
					return;
				}
				if (state.phase == Phase::kBring) {
					state.closeAsked = true;  // (still in the pocket: it stays there)
				}
			}
			if (InHand() && KnockedDown()) {
				Drop();
				return;
			}
			if (NotReadAfterAll()) {
				return;
			}
			switch (state.phase) {
			case Phase::kWaitInventory:
				if (!MenuOpen(RE::InventoryMenu::MENU_NAME) && !MenuOpen(RE::TweenMenu::MENU_NAME)) {
					if (PlainCamera()) {
						if (state.cameraWait > 0.0f) {
							logs::debug("The camera is back after {:.2f} s", state.cameraWait);
						}
						Start();
					} else if (state.cameraWait += a_delta; state.cameraWait > kCameraBack || !PassingCamera()) {
						const auto pending = state.pending;
						const auto spell = state.tome.spell;
						const bool tutor = state.tome.lesson != Lesson::kNone && !state.tome.asksFirst;
						const bool asks = state.tome.asksFirst;
						logs::info("{} read the game's way (the camera didn't come back, it is {})", BookName(pending.book), CameraId());
						state = {};
						if (spell) {
							Tome::Drop();
							if (asks) {
								AskLearning(pending.book, spell, false);
							} else {
								Learn(pending.book, spell, tutor);
							}
							return;
						}
						openBook(pending.description.c_str(), pending.extra, pending.ref.get().get(), pending.book, pending.pos, pending.rot, pending.scale, pending.useDefaultPos);
					}
				} else if (state.clock > kInventoryWait) {
					logs::info("The inventory didn't close: nothing taken out");
					state = {};
					Tome::Drop();
				}
				return;
			case Phase::kSheathe:
				{
					const auto player = Player();
					const bool away = player && !player->AsActorState()->IsWeaponDrawn() &&
					                  player->AsActorState()->GetWeaponState() == RE::WEAPON_STATE::kSheathed;
					if (away || state.clock > kSheatheWait) {
						BeginTakeOut();
					}
					return;
				}
			default:
				break;
			}

			if (state.dropped) {
				if (state.clock >= kDropTime && !Camera::Active()) {
					Finish();
					return;
				}
			} else {
				UpdateWithClips(a_delta);
				if (!Active()) {
					return;
				}
				const int x = mouseX.exchange(0);
				const int y = mouseY.exchange(0);
				UpdateZoom(a_delta, x, y);
				UpdateTilt(a_delta, x, y);
				UpdateLook(a_delta, x, y);
				if (state.kind == Kind::kNote && Out()) {
					UpdateSecond(a_delta);
				}
				DrawAhead();
				TellScripts(false);
			}
			UpdateViewSwitch(a_delta);
			UpdateEyeAim(a_delta);
			UpdateCameraLift(a_delta);
			UpdateHints(a_delta);
			if (!skeletonHook) {
				Pose();
			}
		}

		// ---- hooks ----

		// the game's random idles (AIProcess::RandomlyPlaySpecialIdles, SE 38308 / AE 39281): none for the player while reading
		void SpecialIdlesDetour(RE::AIProcess* a_process, RE::Actor* a_actor)
		{
			if (a_actor && a_actor == Player() && Active()) {
				return;
			}
			specialIdles(a_process, a_actor);
		}

		// the game's own Book Menu isn't opened while its opener runs for us
		void AddMessageDetour(RE::UIMessageQueue* a_queue, const RE::BSFixedString& a_menu, RE::UI_MESSAGE_TYPE a_type, RE::IUIMessageData* a_data)
		{
			if (holdBookMenu && a_type == RE::UI_MESSAGE_TYPE::kShow && a_menu == RE::BookMenu::MENU_NAME) {
				holdBookMenu = false;
				return;
			}
			if (!ownMessage && (a_type == RE::UI_MESSAGE_TYPE::kHide || a_type == RE::UI_MESSAGE_TYPE::kForceHide) && Active() && a_menu == RE::BookMenu::MENU_NAME) {
				bookMenuHidden = true;
			}
			addMessage(a_queue, a_menu, a_type, a_data);
		}

		// a book activated while the hands were still busy with the last one
		std::mutex             laterLock;
		std::optional<Pending> later;
		std::uint64_t          laterFrom{ 0 };

		void OpenBookDetour(const RE::BSString& a_description, const RE::ExtraDataList* a_extra, RE::TESObjectREFR* a_ref, RE::TESObjectBOOK* a_book,
			const RE::NiPoint3& a_pos, const RE::NiMatrix3& a_rot, float a_scale, bool a_useDefaultPos);

		void OpenLater()
		{
			std::optional<Pending> next;
			{
				std::scoped_lock guard(laterLock);
				next = std::exchange(later, std::nullopt);
				if (next && GetTickCount64() > laterFrom + 3000) {
					next.reset();
				}
			}
			const auto ref = next ? next->ref.get() : nullptr;
			if (ref && ref->Get3D() && !ref->IsDisabled() && PlayerFree() && OnlyGameMenus(false)) {
				OpenBookDetour(next->description.c_str(), &ref->extraList, ref.get(), next->book, next->pos, next->rot, next->scale, next->useDefaultPos);
			}
		}

		void ForgetKeys()
		{
			stickX = 0.0f;
			stickY = 0.0f;
			triggers[0] = 0.0f;
			triggers[1] = 0.0f;
			wheel = 0;
			openRequested = false;
			gripRequested = false;
			closeRequested = false;
			takeRequested = false;
		}

		// a spell tome's model: it has to open like the game's books do
		bool PrepareTome(int a_school)
		{
			const auto model = state.takeOut.get();
			if (!model || !state.metrics.rigged) {
				return false;
			}
			for (int i = 0; i < 4; ++i) {
				const auto page = model->GetObjectByName(std::format("Base Page{}", i + 1));
				if (!MaterialOf(page ? page->AsGeometry() : nullptr)) {
					return false;
				}
			}
			if (const auto text = model->GetObjectByName("PageText")) {
				text->SetAppCulled(true);
			}
			Tome::Take(model, a_school);
			return true;
		}

		// A spell tome used in the inventory: the menu hears that nothing was used up, the hands take the book out. True: they do.
		bool OpenTome(RE::TESObjectBOOK* a_book)
		{
			const auto spell = a_book->GetSpell();
			if (!spell) {
				logs::info("{} used the game's way (it teaches no spell)", BookName(a_book));
				return false;
			}
			if (Player()->HasSpell(spell)) {
				logs::info("{} used the game's way ({} {:08X} is known already: the game keeps the tome)", BookName(a_book), spell->GetName(), spell->GetFormID());
				return false;
			}
			if (Active() && state.tome.spell && state.pending.book == a_book && !state.dropped && !state.tome.learned) {
				return true;
			}
			const auto settings = Settings::Copy();
			const bool inventory = MenuOpen(RE::InventoryMenu::MENU_NAME);
			if ((state.dropped || state.phase == Phase::kStow || state.phase == Phase::kRelease) && GetCurrentThreadId() == mainThread) {
				Camera::Stop();
				Finish();
			}
			const char* why = !settings.enabled || !settings.tomes || !settings.fromInventory ? "off in the settings" : !inventory ? "not from the inventory" :
			                  !AnimFiles::Ready() || Clips::tomeFloat.frames.empty() ? "the animation files are missing" : Active() ? "already reading" : NotFreeReason();
			if (!why && !OnlyGameMenus(true)) {
				why = "another menu is open";
			}
			// (Spell Tutor: who may not study it is told so by the mod itself, the book stays where it is)
			const bool tutor = SpellTutor::Ready();
			if (const auto status = SpellTutor::Now(); !why && (status == SpellTutor::Status::kWorking || status == SpellTutor::Status::kFailed)) {
				why = !settings.spellTutor || status == SpellTutor::Status::kFailed ? "left to Spell Tutor" : !tutor ? "Spell Tutor is still busy" : SpellTutor::Refuses(a_book, spell);
			}
			// (Immersive Spell Learning: what it has to say, it says over the open book)
			const bool asks = SpellLearning::There();
			if (!why && asks) {
				const auto status = SpellLearning::Now();
				const bool theirs = status != SpellLearning::Status::kOther && (status != SpellLearning::Status::kWorking || !settings.spellLearning);
				why = theirs ? "left to Immersive Spell Learning" : SpellLearning::Busy() ? "the last tome isn't through yet" : nullptr;
			}
			const int school = Tome::SchoolOf(spell);
			if (!why) {
				Tome::Drop();
				Pages::Close();
				state = {};
				state.pending.book = a_book;
				state.fromInventory = true;
				state.carried = true;
				state.shoulder.Set(settings.leftShoulder ? -1.0f : 1.0f);
				LoadTakeOut();
				if (!PrepareTome(school)) {
					logs::info("{}: its model {} doesn't open like a book: the game's tome instead", BookName(a_book), state.modelPath);
					state.modelPath = Tome::Model(school);
					state.takeOut = LoadModel(state.modelPath.c_str());
					state.metrics = Measure(state.kind, state.takeOut.get());
					if (!PrepareTome(school)) {
						why = "no model that opens";
						state = {};
					}
				}
			}
			if (why) {
				logs::info("{} used the game's way ({}; camera {})", BookName(a_book), why, CameraId());
				return false;
			}
			state.tome.spell = spell;
			logs::info("{}: a spell tome, {}, model {}", BookName(a_book), Tome::Name(school), state.modelPath);
			if (tutor) {
				auto&      tome = state.tome;
				const auto study = SpellTutor::StudyOf(a_book, spell);
				tome.lesson = Lesson::kStudied;
				tome.hours = study.hours;
				tome.studyTime = study.hours > 0.0f ? std::clamp(kStudyLeast + kStudyEachHour * (study.hours - 0.5f), kStudyLeast, kStudyMost) : 0.0f;
				tome.known = tome.knownSeen = study.known;
				logs::info("Spell Tutor: it takes {:.0f} minutes of the game's time, {:.1f} s in the hands{}", study.hours * 60.0f, tome.studyTime,
					study.known >= 0.0f ? std::format(", {:.0f}% is known", study.known * 100.0f) : "");
			}
			if (asks) {
				state.tome.lesson = Lesson::kStudied;
				state.tome.asksFirst = true;
				if (SpellLearning::Now() == SpellLearning::Status::kWorking) {
					state.tome.known = state.tome.knownSeen = SpellLearning::Known(a_book);
					logs::info("Immersive Spell Learning: {:.0f}% of it has been studied", state.tome.known * 100.0f);
				}
			}
			ForgetKeys();
			state.phase = Phase::kWaitInventory;
			CloseInventoryMenus();
			return true;
		}

		// TESObjectBOOK::Read (SE 17439 / AE 17842): teaches the spell or the skill; true: the tome is used up
		bool ReadBookDetour(RE::TESObjectBOOK* a_book, RE::TESObjectREFR* a_reader)
		{
			if (a_book && a_reader && a_reader == Player() && a_book->TeachesSpell()) {
				if (OpenTome(a_book)) {
					return false;
				}
				// (not in the hands: Immersive Spell Learning shows it its own way, the tome is used up all the same once the spell is learned)
				const auto spell = a_book->GetSpell();
				const auto settings = Settings::Copy();
				const bool ours = settings.enabled && settings.fromInventory && settings.tomes && settings.spellLearning;
				if (ours && spell && !a_reader->As<RE::Actor>()->HasSpell(spell) && SpellLearning::There() &&
					SpellLearning::Now() == SpellLearning::Status::kWorking) {
					if (!SpellLearning::Busy()) {
						AskLearning(a_book, spell, false);
					}
					return false;
				}
			}
			return readBook(a_book, a_reader);
		}

		// the Book Menu opener (SE 50122 / AE 51053): every book, note and letter goes through it
		void OpenBookDetour(const RE::BSString& a_description, const RE::ExtraDataList* a_extra, RE::TESObjectREFR* a_ref, RE::TESObjectBOOK* a_book,
			const RE::NiPoint3& a_pos, const RE::NiMatrix3& a_rot, float a_scale, bool a_useDefaultPos)
		{
			if (!a_book) {
				return openBook(a_description, a_extra, a_ref, a_book, a_pos, a_rot, a_scale, a_useDefaultPos);
			}
			if (Active() && state.tome.spell && state.pending.book == a_book && (!a_ref || state.phase == Phase::kWaitInventory)) {
				return;  // (the menu goes on with a tome that wasn't used up at once)
			}
			const auto settings = Settings::Copy();
			const Kind kind = IsNote(a_book) ? Kind::kNote : Kind::kBook;
			const bool inventory = MenuOpen(RE::InventoryMenu::MENU_NAME);
			if (state.dropped || state.phase == Phase::kStow || state.phase == Phase::kRelease) {
				// the last one is out of the hands, the camera still on its way back
				if (a_ref && !inventory) {
					logs::debug("{}: as soon as the hands are free", BookName(a_book));
					std::scoped_lock guard(laterLock);
					later = Pending{ a_description.c_str() ? a_description.c_str() : "", nullptr, a_ref->CreateRefHandle(), a_book, a_pos, a_rot, a_scale, a_useDefaultPos };
					laterFrom = GetTickCount64();
					return;
				}
				if (GetCurrentThreadId() == mainThread) {
					Camera::Stop();
					Finish();
				}
			}
			const bool wanted = settings.enabled && (kind == Kind::kNote ? settings.notes : settings.books) && (!inventory || settings.fromInventory);
			const char* why = !wanted ? "off in the settings" : IsBlackBook(a_book) ? "a Black Book" : !AnimFiles::Ready() ? "the animation files are missing" : !addMessage ? "a hook is missing" : Active() ? "already reading" : NotFreeReason();
			if (!why && !OnlyGameMenus(inventory)) {
				why = "another menu is open";
			}
			if (!why) {
				state = {};
				state.kind = kind;
				state.pending = { a_description.c_str() ? a_description.c_str() : "", const_cast<RE::ExtraDataList*>(a_extra),
					a_ref ? a_ref->CreateRefHandle() : RE::ObjectRefHandle{}, a_book, a_pos, a_rot, a_scale, a_useDefaultPos };
				state.fromInventory = inventory;
				state.leftHand = settings.leftHand;
				state.shoulder.Set(settings.leftShoulder ? -1.0f : 1.0f);
				state.carried = !a_ref && Carried(a_book);
				state.listeners = ReadEvent::Find(a_book, a_extra, a_ref);
				const bool others = OtherTexts::Is(state.pending.description);
				if (others) {
					state.pending.written = OtherTexts::Ask(state.pending.description, kind == Kind::kNote);
				}
				LoadTakeOut();
				LogText();
				why = others && !state.pending.written ? "its mod didn't give us its text" : !state.takeOut ? "its model can't be loaded" : !state.metrics.rigged ? "its model has other bones than the game's books" : !PreparePages() ? "its model has no pages for text" : nullptr;
				if (why) {
					state = {};
				}
			}
			if (why) {
				logs::info("{} read the game's way ({}{}; camera {})", BookName(a_book), why, inventory ? ", from the inventory" : "", CameraId());
				return openBook(a_description, a_extra, a_ref, a_book, a_pos, a_rot, a_scale, a_useDefaultPos);
			}
			// (what else the game does when a book is opened still happens)
			state.readFrom = GetTickCount64();
			state.readTold = false;
			holdBookMenu = true;
			openBook(a_description, a_extra, a_ref, a_book, a_pos, a_rot, a_scale, a_useDefaultPos);
			if (std::exchange(holdBookMenu, false)) {
				// The game's opener didn't open anything: another mod that hooked it too does something else with the book (takes it).
				logs::info("{} isn't read after all (another mod took it over): nothing for the hands", BookName(a_book));
				state = {};
				return;
			}
			state.scripted = a_ref && ReadEvent::Scripted(*a_ref);
			bookMenuHidden = false;
			ForgetKeys();
			if (inventory || !PlainCamera()) {
				if (!PlainCamera()) {
					logs::debug("The camera is a menu's or on its way ({}): waiting for it", CameraId());
				}
				state.phase = Phase::kWaitInventory;
				if (inventory) {
					CloseInventoryMenus();
				}
				return;
			}
			Start();
		}

		std::filesystem::path AnimationFolder() { return Settings::Path().parent_path() / "CrimsonBooks" / "Animations"; }

		void UpdateHead();

		struct PlayerUpdate
		{
			static void thunk(RE::PlayerCharacter* a_this, float a_delta)
			{
				HoldFeet();
				ImprovedCamera::Tick(a_delta);
				func(a_this, a_delta);
				mainThread = GetCurrentThreadId();
				SpellTutor::Tick(a_delta);
				SpellLearning::Tick(a_delta);
				Update(a_delta);
				TellClosed();
				ScholarsHabit::Tick(a_delta);
				UpdateGlint();
				WatchGiven(a_delta);
				Idles::Tick(OnlyReading(), state.legsWeight > 0.5f && !state.seated);
				UpdateText();
				if (!Active() && animationsRequested.exchange(false)) {
					AnimFiles::Load(AnimationFolder());
				}
				if (!Active()) {
					OpenLater();
				}
				Paper::Tick();
				Arms::Tick();
				Falling::Tick(a_delta);
				Pages::Tick();
				UpdateHandOver(a_delta);
				KeepStand((Active() && (!state.dropped || state.handed.on)) || Tome::Busy() || BookLight::Busy() || PageGlint::Busy());
				Tome::Tick(a_delta, stand.get());
				if (BookLight::Busy()) {
					BookLight::Tick(a_delta, stand.get(), Settings::One(&Settings::Values::lightPower));
				}
				PageGlint::Tick(a_delta, stand.get());
				FadeHud(a_delta);
				HudMode::Tick();
				Overlays::Tick();
				Camera::Update(a_delta);
				Camera::PlaceAgain();
				UpdateHead();
				FieldOfView::Update(Root(false) != nullptr);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// The player's 3D update (SE 39446 / AE 40522) animates and updates the 3rd person body, then calls
		// NiAVObject::Update on the 1st person skeleton (+0xD7, this call). Our pose goes on right after it.
		struct PlayerSkeletonsUpdate
		{
			static void thunk(RE::NiAVObject* a_object, RE::NiUpdateData* a_data)
			{
				func(a_object, a_data);
				Pose();
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// the head isn't drawn while the camera is in it or right at it (going to the eyes and away from them too)
		void UpdateHead()
		{
			const auto  root = Active() && Camera::Active() ? Root(false) : nullptr;
			const auto  head = root ? Head() : nullptr;
			const auto  drawn = RE::Main::WorldRootCamera();
			const auto  at = Camera::Placed() ? *Camera::Placed() : drawn ? drawn->world.translate : NiPoint3{};
			const float away = head ? at.GetDistance(ApplyTo(head->world, kHeadMiddle)) / BodyScale() : 1000.0f;
			const bool  arms = root && !state.dropped && state.phase >= Phase::kBring && state.view >= kArmsOnly;
			if (!arms) {
				WholeBody();
			}
			HideHead(away < (state.headHidden ? kHeadShown : kHeadHidden));
			if (arms) {
				Arms::Only(root);
			}
		}

		// not only the arms any more
		void WholeBody()
		{
			if (Arms::On()) {
				Arms::Whole();
				state.headChecked = FLT_MAX;  // (the head is looked for again: some of it may have been left out with the body)
			}
		}

		// the body isn't drawn, what the hands hold is (it hangs beside it)
		void HideBody(bool a_hide)
		{
			const auto root = a_hide || state.bodyAway ? Root(false) : nullptr;
			state.bodyAway = a_hide;
			if (root) {
				root->SetAppCulled(a_hide || (FirstPersonView() && state.culledInFirst));
			}
		}

		// The game stays in its 1st person: the body that reads is drawn there, the 1st person arms aren't (and back)
		void ShowBodyInFirst(bool a_show)
		{
			if (state.bodyInFirst == a_show && !a_show) {
				return;
			}
			const auto body = Root(false);
			const auto arms = Root(true);
			if (a_show && !state.bodyInFirst) {
				state.bodyWasCulled = body && body->GetAppCulled();
				state.armsWereCulled = arms && arms->GetAppCulled();
				state.bodyWasHidden = body && body->GetFlags().any(RE::NiAVObject::Flag::kHidden);
			}
			state.bodyInFirst = a_show;
			if (body) {
				body->SetAppCulled(a_show ? state.bodyAway : state.bodyWasCulled);
				if (state.bodyWasHidden) {
					a_show ? body->GetFlags().reset(RE::NiAVObject::Flag::kHidden) : body->GetFlags().set(RE::NiAVObject::Flag::kHidden);
				}
			}
			if (arms) {
				arms->SetAppCulled(a_show ? true : state.armsWereCulled);
			}
		}

		// The game fades the body out when the 3rd person camera comes close to it (ours sits above the shoulder or at the
		// eyes): the arms and hands went see-through. It stays whole while we hold the camera.
		void KeepBodyShown()
		{
			if (!Active() || !Camera::Active()) {
				return;
			}
			const auto player = Player();
			const auto root = player ? player->Get3D(false) : nullptr;
			if (const auto fade = root ? root->AsFadeNode() : nullptr) {
				auto& fadeData = fade->GetRuntimeData();
				if (fadeData.currentFade < 1.0f) {
					fadeData.currentFade = 1.0f;
				}
			}
		}

		// the camera was just set; bones something animated again after the pose get it back
		void AfterCamera()
		{
			if (!Active()) {
				return;
			}
			KeepBodyShown();
			if (state.gameFirst && !state.dropped) {
				ShowBodyInFirst(true);
			} else if (state.bodyAway) {
				HideBody(true);  // (the game shows it when its camera goes to 3rd person)
			}
			if (state.posed && Body::Ready()) {
				Body::Reassert();
			}
		}

		// The movement keys don't reach the feet, even when another mod switches their handler on again (mods that let you walk while a
		// menu is open).
		struct MovementKeys
		{
			static bool thunk(RE::MovementHandler* a_this, RE::InputEvent* a_event)
			{
				return !FeetStill() && func(a_this, a_event);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// ... and whatever moves the player all the same (keys another mod reads, an animation) gets nowhere: the game's last word on
		// how far the body goes this frame. Up and down, and which way it looks, are left alone.
		struct PlayerMoves
		{
			static void thunk(RE::PlayerCharacter* a_this, float a_delta, NiPoint3& a_first, NiPoint3& a_second)
			{
				func(a_this, a_delta, a_first, a_second);
				if (FeetStill() && !state.seated) {
					a_first.x = a_first.y = 0.0f;
					a_second.x = a_second.y = 0.0f;
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// while the hands are busy no menu opens
		struct MenuOpenButton
		{
			static bool thunk(RE::MenuOpenHandler* a_this, RE::ButtonEvent* a_event)
			{
				if (Active() && state.phase != Phase::kWaitInventory) {
					return true;
				}
				return func(a_this, a_event);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		bool MatchesMapped(const RE::ButtonEvent* a_button, const RE::BSFixedString& a_event, RE::ControlMap::InputContextID a_context)
		{
			const auto device = a_button->GetDevice();
			if (device == RE::INPUT_DEVICE::kGamepad) {
				const int code = Keys::Code(a_button);
				return code != Keys::kNone && OnPad(a_event, a_context, code);
			}
			return std::ranges::contains(MappedKeys(a_event, device, a_context), a_button->GetIDCode());
		}

		std::span<const std::string_view> CoveringMenus()
		{
			static const std::array<std::string_view, 17> menus{ RE::InventoryMenu::MENU_NAME, RE::MagicMenu::MENU_NAME, RE::TweenMenu::MENU_NAME,
				RE::JournalMenu::MENU_NAME, RE::FavoritesMenu::MENU_NAME, RE::ContainerMenu::MENU_NAME, RE::BarterMenu::MENU_NAME,
				RE::GiftMenu::MENU_NAME, RE::StatsMenu::MENU_NAME, RE::MapMenu::MENU_NAME, RE::DialogueMenu::MENU_NAME,
				RE::CraftingMenu::MENU_NAME, RE::LockpickingMenu::MENU_NAME, RE::SleepWaitMenu::MENU_NAME, RE::TrainingMenu::MENU_NAME,
				RE::MessageBoxMenu::MENU_NAME, RE::LevelUpMenu::MENU_NAME };
			return menus;
		}

		bool CoveringMenu(const RE::BSFixedString& a_name)
		{
			return std::ranges::contains(CoveringMenus(), std::string_view{ a_name.c_str() });
		}

		bool CoveringMenuOpen()
		{
			return std::ranges::any_of(CoveringMenus(), [](std::string_view a_name) { return !a_name.empty() && MenuOpen(a_name); });
		}

		bool MenuIs(const RE::IMenu& a_menu, std::string_view a_name)
		{
			const auto ui = RE::UI::GetSingleton();
			return ui && ui->GetMenu(a_name).get() == &a_menu;
		}

		// a menu that is worked with the keys or the mouse, whoever made it (the HUD and what mods add to the screen aren't)
		bool TakesKeys(const RE::IMenu& a_menu)
		{
			using F = RE::UI_MENU_FLAGS;
			if (a_menu.menuFlags.all(F::kPausesGame) && a_menu.menuFlags.none(F::kAlwaysOpen)) {
				return true;
			}
			// (QuickLoot's list comes up by itself when a container is in front of you)
			return a_menu.menuFlags.any(F::kUsesMenuContext, F::kModal) && a_menu.menuFlags.none(F::kAlwaysOpen) && !MenuIs(a_menu, "LootMenu") &&
			       !std::ranges::contains(state.menusBefore, &a_menu);
		}

		void RememberMenus()
		{
			const auto ui = RE::UI::GetSingleton();
			if (!ui) {
				return;
			}
			for (const auto& name : { RE::MessageBoxMenu::MENU_NAME, RE::DialogueMenu::MENU_NAME }) {
				if (MenuOpen(name)) {
					return;  // (that one has the keys)
				}
			}
			for (const auto& menu : ui->menuStack) {
				if (menu && TakesKeys(*menu)) {
					state.menusBefore.push_back(menu.get());
				}
			}
			if (!state.menusBefore.empty()) {
				logs::debug("{} menus are open already and don't mind the reading", state.menusBefore.size());
			}
		}

		bool InputMenuOpen()
		{
			const auto ui = RE::UI::GetSingleton();
			return ui && std::ranges::any_of(ui->menuStack, [](const auto& a_menu) { return a_menu && TakesKeys(*a_menu); });
		}

		// the console, a message box...: the keys are theirs (also when another mod keeps the game going behind them)
		bool TypingElsewhere()
		{
			if (InputMenuOpen()) {
				return true;
			}
			const auto ui = RE::UI::GetSingleton();
			const auto controls = RE::ControlMap::GetSingleton();
			return (ui && ui->GameIsPaused()) || MenuOpen(RE::Console::MENU_NAME) || (controls && controls->GetRuntimeData().textEntryCount > 0);
		}

		// Esc, Tab, B, or what they were changed to
		bool IsWayOut(const RE::ButtonEvent* a_button, int a_code, const RE::UserEvents& a_events)
		{
			using Context = RE::ControlMap::InputContextID;
			const auto device = a_button->GetDevice();
			return (device == RE::INPUT_DEVICE::kKeyboard && (a_code == 0x01 || a_code == 0x0F)) || (device == RE::INPUT_DEVICE::kGamepad && a_code == Keys::kPadB) ||
			       MatchesMapped(a_button, a_events.cancel, Context::kMenuMode) || MatchesMapped(a_button, a_events.tweenMenu, Context::kGameplay);
		}

		// Easy2Read's key. Where it is the game's own key for something the hands do too, a tap shows the text and holding it does
		// that. nullopt: another key.
		std::optional<bool> TextKey(const RE::ButtonEvent* a_button, const RE::UserEvents& a_events)
		{
			constexpr float kHeld = 0.35f;
			const auto      device = a_button->GetDevice();
			const auto      key = EasyText::Key(device);
			if (!key || a_button->GetIDCode() != key || state.tome.spell) {
				return std::nullopt;
			}
			const bool view = IsTextKey(device, a_events.togglePOV);
			const bool grip = !view && IsTextKey(device, a_events.readyWeapon) && state.kind == Kind::kNote && !state.metrics.wide;
			const bool shoulder = !view && !grip && IsTextKey(device, a_events.sneak);
			const bool take = !view && !grip && !shoulder && IsTextKey(device, a_events.activate);
			if (a_button->IsDown()) {
				if (EasyText::IsOpen()) {
					textRequested = kCloseText;
				} else if (view || grip || shoulder || take) {
					textPressed = true;
				} else {
					textRequested = static_cast<int>(device);
				}
			} else if (textPressed && a_button->IsUp()) {
				textPressed = false;
				textRequested = static_cast<int>(device);
			} else if (textPressed && a_button->HeldDuration() >= kHeld) {
				textPressed = false;
				if (view) {
					switchRequested = true;
				} else if (grip) {
					gripRequested = state.phase == Phase::kReading;
				} else if (shoulder) {
					shoulderRequested = Held();
				} else {
					takeRequested = state.phase != Phase::kBring;
				}
			}
			return true;
		}

		// the keys while something is read; false: not ours
		bool ReadingKey(const RE::ButtonEvent* a_button, int a_code, const RE::UserEvents& a_events)
		{
			using Context = RE::ControlMap::InputContextID;
			if (state.dropped || !(Out() || Floating()) || TypingElsewhere()) {
				return false;
			}
			const bool reading = state.phase == Phase::kReading;
			const bool held = Held();
			const bool down = a_button->IsDown();
			const auto device = a_button->GetDevice();
			const auto id = a_button->GetIDCode();
			const bool pad = device == RE::INPUT_DEVICE::kGamepad;
			const bool keyboard = device == RE::INPUT_DEVICE::kKeyboard;
			if (const auto text = TextKey(a_button, a_events)) {
				return *text;
			}
			if (EasyText::IsOpen()) {
				// (the wheel and the scroll bar are its own, the rest does nothing but the way out: that closes the text first)
				if (device == RE::INPUT_DEVICE::kMouse) {
					return id != 0 && id != RE::BSWin32MouseDevice::Key::kWheelUp && id != RE::BSWin32MouseDevice::Key::kWheelDown;
				}
				triggers[0] = 0.0f;
				triggers[1] = 0.0f;
				if (IsWayOut(a_button, a_code, a_events)) {
					if (down) {
						textRequested = kCloseText;
					}
					return true;
				}
				return (pad && (a_code == Keys::kPadLT || a_code == Keys::kPadRT)) ||
				       std::ranges::any_of(std::array{ &a_events.nextPage, &a_events.prevPage }, [&](const auto* a_key) { return MatchesMapped(a_button, *a_key, Context::kBook); }) ||
				       std::ranges::any_of(std::array{ &a_events.readyWeapon, &a_events.togglePOV, &a_events.sneak, &a_events.activate, &a_events.shout, &a_events.quicksave, &a_events.quickload },
						   [&](const auto* a_key) { return MatchesMapped(a_button, *a_key, Context::kGameplay); });
			}
			if (device == RE::INPUT_DEVICE::kMouse && (id == RE::BSWin32MouseDevice::Key::kWheelUp || id == RE::BSWin32MouseDevice::Key::kWheelDown)) {
				if (down && held) {
					wheel += id == RE::BSWin32MouseDevice::Key::kWheelUp ? 1 : -1;
				}
				return true;
			}
			if (keyboard && (a_code == 0x0D || a_code == 0x4E || a_code == 0x0C || a_code == 0x4A)) {  // + and -
				if (down && held) {
					wheel += a_code == 0x0D || a_code == 0x4E ? 1 : -1;
				}
				return true;
			}
			if (pad && (a_code == Keys::kPadLT || a_code == Keys::kPadRT) && !PagesOnTriggers(a_events)) {
				triggers[a_code == Keys::kPadRT ? 1 : 0] = a_button->IsUp() ? 0.0f : a_button->Value();
				return true;
			}
			const int dir = MatchesMapped(a_button, a_events.nextPage, Context::kBook) ? 1 : MatchesMapped(a_button, a_events.prevPage, Context::kBook) ? -1 : 0;
			if (dir != 0) {
				if (state.tome.spell) {
					return true;  // (it opens by itself, and there is nothing to turn)
				}
				if (down && reading) {
					(state.kind == Kind::kNote ? flipRequested : pageRequested) = dir;
				} else if (down && dir > 0 && state.kind == Kind::kBook && state.phase != Phase::kOpen) {
					openRequested = true;  // (pressed while it comes out: it opens once it's in the hands)
				}
				return true;
			}
			if (MatchesMapped(a_button, a_events.readyWeapon, Context::kGameplay)) {
				if (down && reading && state.kind == Kind::kNote) {
					gripRequested = true;
				}
				return true;
			}
			if (const auto* key = state.light.spell ? LightKey(a_events, device) : nullptr; key && MatchesMapped(a_button, *key, Context::kGameplay)) {
				if (down && reading) {
					lightRequested = true;
				}
				return true;
			}
			if (MatchesMapped(a_button, a_events.togglePOV, Context::kGameplay)) {
				if (down) {
					switchRequested = true;
				}
				return true;
			}
			if (MatchesMapped(a_button, a_events.sneak, Context::kGameplay)) {
				if (down && held) {
					shoulderRequested = true;
				}
				return true;
			}
			if (MatchesMapped(a_button, a_events.sprint, Context::kGameplay)) {
				return !a_button->IsUp();  // (the feet stand still; a key held since before is let go as usual)
			}
			if (IsWayOut(a_button, a_code, a_events)) {
				if (down) {
					closeRequested = true;
				}
				return true;
			}
			if (MatchesMapped(a_button, a_events.activate, Context::kGameplay)) {
				if (down && state.phase != Phase::kBring && !state.tome.spell) {
					takeRequested = true;
				}
				return true;
			}
			// (no saves with the controls switched off)
			return MatchesMapped(a_button, a_events.quicksave, Context::kGameplay) || MatchesMapped(a_button, a_events.quickload, Context::kGameplay);
		}

		// Which device the hints are for: whichever was used last. A nudge of the mouse isn't enough (it may be the desk).
		void WatchDevice(const RE::InputEvent* a_event)
		{
			constexpr float kPushed = 0.35f;
			constexpr int   kMoved = 60;
			static int      moved{ 0 };
			if (const auto stick = a_event->AsThumbstickEvent()) {
				if (std::hypot(stick->xValue, stick->yValue) > kPushed) {
					gamepad = true;
					moved = 0;
				}
			} else if (const auto mouse = a_event->AsMouseMoveEvent()) {
				moved = std::min(moved + std::abs(mouse->mouseInputX) + std::abs(mouse->mouseInputY), kMoved);
				if (moved >= kMoved) {
					gamepad = false;
				}
			} else if (const auto button = a_event->AsButtonEvent(); button && button->IsDown() && button->GetDevice() != RE::INPUT_DEVICE::kNone) {
				gamepad = button->GetDevice() == RE::INPUT_DEVICE::kGamepad;
				moved = 0;
			}
		}

		// The left stick to the side turns the pages too (the feet stand still). Each push turns one, and it has to have been let
		// go since the reading began: you may have walked up to the book with it.
		void TurnWithStick(const RE::ThumbstickEvent& a_stick)
		{
			constexpr float kPush = 0.7f;
			constexpr float kLetGo = 0.35f;
			const float     x = a_stick.xValue;
			const auto      now = GetTickCount64();
			if (now - std::exchange(stickSeen, now) > 200 || std::hypot(x, a_stick.yValue) < kLetGo) {
				stickLetGo = true;  // (at rest it doesn't tell anything)
			}
			if (state.phase != Phase::kReading || state.tome.spell) {
				stickLetGo = stickLetGo && std::hypot(x, a_stick.yValue) < kLetGo;
			} else if (stickLetGo && std::abs(x) > kPush && std::abs(x) > 2.0f * std::abs(a_stick.yValue)) {
				stickLetGo = false;
				(state.kind == Kind::kNote ? flipRequested : pageRequested) = x > 0.0f ? 1 : -1;
			}
		}

		bool WantsToWalk(RE::InputEvent* a_event, const RE::UserEvents* a_events)
		{
			if (!a_events || !Active()) {
				return false;
			}
			if (const auto stick = a_event->AsThumbstickEvent()) {
				return stick->IsLeft() && std::hypot(stick->xValue, stick->yValue) > 0.3f;
			}
			const auto button = a_event->AsButtonEvent();
			return button && button->IsPressed() && std::ranges::any_of(std::array{ &a_events->forward, &a_events->back, &a_events->strafeLeft, &a_events->strafeRight }, [&](const auto* a_key) {
				return MatchesMapped(button, *a_key, RE::ControlMap::InputContextID::kGameplay);
			});
		}

		class EventSink :
			public RE::BSTEventSink<RE::InputEvent*>,
			public RE::BSTEventSink<RE::TESHitEvent>,
			public RE::BSTEventSink<RE::MenuOpenCloseEvent>,
			public RE::BSTEventSink<RE::TESBookReadEvent>
		{
		public:
			static EventSink* Get()
			{
				static EventSink sink;
				return &sink;
			}

			RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override
			{
				if (!a_event) {
					return RE::BSEventNotifyControl::kContinue;
				}
				HoldFeet();
				const auto userEvents = RE::UserEvents::GetSingleton();
				for (auto event = *a_event; event; event = event->next) {
					if (WantsToWalk(event, userEvents)) {
						moveWish = GetTickCount64();
					}
					WatchDevice(event);
					if (EasyText::IsOpen()) {
						stickX = 0.0f;  // (the mouse and the sticks are its own)
						stickY = 0.0f;
					} else if (!state.dropped && !state.leaving && (Out() || Floating()) && !TypingElsewhere()) {
						// (they move the letter or the view over it, not the game's camera)
						if (const auto mouse = event->AsMouseMoveEvent()) {
							mouseX += std::exchange(mouse->mouseInputX, 0);
							mouseY += std::exchange(mouse->mouseInputY, 0);
						} else if (const auto stick = event->AsThumbstickEvent()) {
							if (stick->IsRight()) {
								stickX = std::exchange(stick->xValue, 0.0f);
								stickY = std::exchange(stick->yValue, 0.0f);
							} else {
								TurnWithStick(*stick);
							}
						}
					} else {
						stickX = 0.0f;  // (it is a menu's now: not held where it was)
						stickY = 0.0f;
					}
					const auto button = event->AsButtonEvent();
					if (!button) {
						continue;
					}
					const int code = Keys::Code(button);

					if (Active() && userEvents && ReadingKey(button, code, *userEvents)) {
						// (it's ours: the game and other mods don't get it)
						button->SetUserEvent(""sv);
						button->SetIDCode(0xFF);
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* a_event, RE::BSTEventSource<RE::TESHitEvent>*) override
			{
				const auto player = Player();
				if (a_event && player && Active() && a_event->target.get() == player && a_event->cause && a_event->cause.get() != player) {
					const auto source = RE::TESForm::LookupByID(a_event->source);
					const bool struck = a_event->projectile ? !source || !source->As<RE::MagicItem>() : source && source->Is(RE::FormType::Weapon);
					logs::debug("Hit reported: by {}, with {} ({:08X}){}", a_event->cause->GetDisplayFullName(), source ? source->GetName() : "nothing known",
						a_event->source, struck ? "" : ": counts if it takes health");
					hitRequested = std::max(hitRequested.load(), static_cast<int>(struck ? kStruck : kTouched));
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (a_event) {
					SpellLearning::MenuChanged(a_event->menuName);
				}
				if (!a_event || !a_event->opening) {
					return RE::BSEventNotifyControl::kContinue;
				}
				const auto ui = RE::UI::GetSingleton();
				const auto menu = ui ? ui->GetMenu(a_event->menuName) : nullptr;
				if (menu && menu->menuFlags.all(RE::UI_MENU_FLAGS::kPausesGame)) {
					ImprovedCamera::ShowBody();  // (some menus show the player)
				}
				const bool covers = CoveringMenu(a_event->menuName) || a_event->menuName == RE::Console::MENU_NAME || a_event->menuName == RE::LoadingMenu::MENU_NAME ||
				                    (menu && TakesKeys(*menu));
				if (covers) {
					// (the player's update, which looks after it, stands still while a menu pauses the game)
					HideHud(false, true);
				}
				if (!Active()) {
					return RE::BSEventNotifyControl::kContinue;
				}
				if (covers) {
					EasyText::Close();
				}
				if (a_event->menuName == RE::LoadingMenu::MENU_NAME) {
					abortRequested = true;
				} else if (a_event->menuName == RE::BookMenu::MENU_NAME) {
					logs::warn("The game's Book Menu opened over the reading: closed");
					ownMessage = true;
					QueueMenu(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
					ownMessage = false;
				} else if (state.phase != Phase::kWaitInventory && a_event->menuName != RE::MessageBoxMenu::MENU_NAME && CoveringMenu(a_event->menuName)) {
					logs::info("{} opened over the reading: putting it away", a_event->menuName.c_str());
					MenuOver();
					closeRequested = true;
				} else if (state.phase != Phase::kWaitInventory && ((menu && TakesKeys(*menu)) || a_event->menuName == RE::MessageBoxMenu::MENU_NAME)) {
					logs::info("{} opened over the reading: it has the keys", a_event->menuName.c_str());
					MenuOver();
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESBookReadEvent* a_event, RE::BSTEventSource<RE::TESBookReadEvent>*) override
			{
				if (a_event) {
					readHeardOf = a_event->baseFormID;
					readHeard = GetTickCount64();
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		void InstallSkeletonHook()
		{
			const auto  address = REL::RelocationID(39446, 40522).address() + 0xD7;
			const auto* bytes = reinterpret_cast<const std::uint8_t*>(address);
			if (bytes[0] != 0xE8) {
				logs::warn("Player skeleton update call not found (bytes {:02X} {:02X} {:02X} {:02X} {:02X}); posing from the player update instead",
					bytes[0], bytes[1], bytes[2], bytes[3], bytes[4]);
				return;
			}
			PlayerSkeletonsUpdate::func = SKSE::GetTrampoline().write_call<5>(address, PlayerSkeletonsUpdate::thunk);
			skeletonHook = true;
			logs::info("Hooked the player skeleton update (the arms are posed there)");
		}

	}

	// These change the start of game functions, which other mods may hook too. Many of them copy what they find there while SKSE
	// loads them and don't expect another hook: the game crashed on its way to the main menu. So ours come last, on top of theirs,
	// and before the main menu nothing of this mod runs.
	void InstallLateHooks()
	{
		Hook::Attach(openBook, &OpenBookDetour, REL::RelocationID(50122, 51053), "the Book Menu opener");
		Hook::Attach(readBook, &ReadBookDetour, REL::RelocationID(17439, 17842), "the reading of spell tomes");
		Hook::Attach(addMessage, &AddMessageDetour, REL::RelocationID(13530, 13631), "the menu messages");
		Hook::Attach(specialIdles, &SpecialIdlesDetour, REL::RelocationID(38308, 39281), "the random idles");
		BookEvents::Install();
		OtherTexts::Install();
		FieldOfView::Install(WantedView);
	}

	void InstallHooks()
	{
		InstallSkeletonHook();
		REL::Relocation<std::uintptr_t> player{ RE::VTABLE_PlayerCharacter[0] };
		PlayerUpdate::func = player.write_vfunc(0xAD, PlayerUpdate::thunk);
		REL::Relocation<std::uintptr_t> menuOpen{ RE::VTABLE_MenuOpenHandler[0] };
		MenuOpenButton::func = menuOpen.write_vfunc(REL::VersionShift(0x05, 2, SKSE::RUNTIME_SSE_1_7_99), MenuOpenButton::thunk);
		Camera::InstallHooks(AfterCamera, LimitCamera);
		logs::info("Hooked PlayerCharacter::Update and MenuOpenHandler::ProcessButton");
	}

	// What holds the feet has the last word only on top of other mods' hooks: those that change how the player walks came first.
	void InstallFeetHooks()
	{
		REL::Relocation<std::uintptr_t> player{ RE::VTABLE_PlayerCharacter[0] };
		PlayerMoves::func = player.write_vfunc(kModifyMovementData, PlayerMoves::thunk);
		REL::Relocation<std::uintptr_t> movement{ RE::VTABLE_MovementHandler[0] };
		MovementKeys::func = movement.write_vfunc(0x01, MovementKeys::thunk);
		logs::info("Hooked PlayerCharacter::ModifyMovementData and MovementHandler::CanProcess");
	}

	void OnDataLoaded()
	{
		InstallLateHooks();
		InstallFeetHooks();
		Idles::Install();
		HudMode::Install();
		AnimFiles::Load(AnimationFolder());
		Pages::Install();
		if (const auto ui = RE::UI::GetSingleton()) {
			ui->AddEventSink<RE::MenuOpenCloseEvent>(EventSink::Get());
		}
		if (const auto events = RE::ScriptEventSourceHolder::GetSingleton()) {
			events->AddEventSink<RE::TESHitEvent>(EventSink::Get());
			events->AddEventSink<RE::TESBookReadEvent>(EventSink::Get());
		}
	}

	void OnInputLoaded()
	{
		if (const auto input = RE::BSInputDeviceManager::GetSingleton()) {
			// first in line: the reading's keys are taken out before the game sees them
			input->PrependEventSink(EventSink::Get());
		}
	}

	void Reset()
	{
		SpellTutor::Reset();
		SpellLearning::Reset();
		BookEvents::Forget();
		ScholarsHabit::Reset();
		EasyText::Close();
		Tome::Drop();
		KeepStand(false);
		BookLight::Drop();
		PageGlint::Drop();
		ImprovedCamera::ShowBody();
		if (Active()) {
			logs::info("Reading dropped (game load)");
			EndHandOver();
			WholeBody();
			HideHead(false);
			HideBody(false);
			ReleaseBody();
			EndGameFirst();
			Paper::Drop();
			Detach(state.takeOut);
			Detach(state.second);
			RestoreControls();
		}
		given = {};
		HideHud(false, true);
		Camera::Reset();
		state = {};
		Pages::Close();
		Hints::Hide();
		closeRequested = false;
		takeRequested = false;
		hitRequested = kNoHit;
		Falling::Reset();
		switchRequested = false;
		shoulderRequested = false;
		abortRequested = false;
		flipRequested = 0;
		pageRequested = 0;
		openRequested = false;
		gripRequested = false;
		lightRequested = false;
	}

	// (the game saves which controls are on: the reading takes them again in the next frame)
	void BeforeSave()
	{
		if (Active() && !state.disabledControls.empty()) {
			MenuOver();
		}
	}

	// (a game saved while they were off, by an older version or after such a dialogue)
	void AfterLoad()
	{
		given = { 0, kWatchGiven };
		for (const auto flag : kHeldControls) {
			given.flags |= static_cast<std::uint32_t>(flag);
		}
	}

	void ReadAnimations() { animationsRequested = true; }
}
