#pragma once

// Data/SKSE/Plugins/CrimsonBooks_User.json: the menu's settings. The mod doesn't ship this file (defaults are in the
// code), so under Mod Organizer 2 it lands in overwrite.
namespace Settings
{
	struct Values
	{
		bool enabled{ true };

		// what is taken into the hands
		bool books{ true };
		bool notes{ true };            // notes, letters and treasure maps
		bool tomes{ true };            // spell tomes shine, float and fall apart (else they are gone at once, as in the game)
		bool fromInventory{ true };    // reading from the inventory closes it and takes the item out
		bool backToInventory{ true };  // ... and opens it again afterwards
		bool tomeToInventory{ false };  // ... after a spell was learned from a tome
		bool hideHud{ true };          // all of the HUD but what it has to tell

		bool  firstPerson{ false };  // the camera goes to the eyes, also when the game is in 3rd person
		float lookAround{ 1.0f };  // how far the camera goes with the mouse (0 = not at all)
		bool  leftShoulder{ false };  // 3rd person: the camera is over the left shoulder (the swap key changes it)

		// the camera higher or lower than normal (units, over the shoulder; at the eyes a small part of it)
		bool  adjustCamera{ false };
		float cameraBooks{ 0.0f };
		float cameraNotes{ 0.0f };  // notes, letters and treasure maps
		float cameraTomes{ 0.0f };

		bool leftHand{ false };  // letters are held in the left hand (the change grip key turns it round)

		// how fast the hands take things out, open them and put them away (1 = normal)
		float animationSpeed{ 1.0f };
		bool  flipNotes{ true };
		bool  lightSpell{ true };  // a light spell you know lights the page (a key while reading)
		float lightPower{ 1.0f };
		bool  putBack{ false };  // read where it lay: back to that place afterwards (else the hands let it fall)

		// the control hints on the screen while reading
		bool  showHints{ true };
		float hintHeight{ 0.92f };  // of the screen, from the top
		float hintSize{ 0.85f };
		int   padButtons{ 0 };  // a gamepad's: Keys::Pad

		// attacked while reading
		bool dropWhenHit{ true };
		bool readyWeapons{ true };

		// other mods
		bool spellTutor{ true };  // tomes are studied in the hands by its rules (else it does that its own way)
		bool spellLearning{ true };  // ... by those of Immersive Spell Learning
		bool convenientReading{ true };  // the pages' text in the font size and ink of Convenient Reading UI
		bool scholarsHabit{ true };  // A Scholar's Habit counts what is read in the hands
		bool scholarsGlint{ true };  // ... and the page shines when it gives its bonus

		std::string language{ "auto" };  // Lang ids, "auto" = the game's

		bool debugLog{ false };

		bool operator==(const Values&) const = default;
	};

	void                  Load();
	void                  Save();  // only writes when something changed
	Values&               Get();   // lock first when changing
	std::mutex&           Lock();
	Values                Copy();

	// one of them (asked every frame: no copy of them all)
	template <class T>
	T One(T Values::*a_field)
	{
		std::scoped_lock guard(Lock());
		return Get().*a_field;
	}

	std::filesystem::path Path();
}
