#pragma once

// The mods this one has a patch for, and whether each of these works: for the menu and the log.
namespace Compatibility
{
	enum class State
	{
		kMissing,  // not installed
		kWorking,
		kWaiting,  // it is known once a game is loaded
		kOff,      // switched off: the patch, or the mod itself
		kProblem
	};

	// which switches it has in the menu
	enum class Switches
	{
		kNone,
		kSpellTutor,
		kSpellLearning,
		kScholarsHabit,
		kConvenientReading
	};

	struct Mod
	{
		const char* name;
		State       state{ State::kMissing };
		const char* what;  // what the patch does (English: the key of its translation)
		const char* note{ nullptr };  // why it doesn't work
		Switches    switches{ Switches::kNone };
	};

	void             Install();  // the game's data is loaded: which mods are there
	std::vector<Mod> Mods();     // any thread
}
