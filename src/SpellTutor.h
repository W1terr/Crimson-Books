#pragma once

// The mod Spell Tutor: a spell tome has to be studied, that takes time and may fail. Its script looks at a tome the game has used up
// while the inventory is open, which is long closed here. So the book is taken out and studied in the hands first; then the script is
// called with the very tome, decides by its own rules (and says so), and the book shows what came of it. Nothing of the mod is changed.
namespace SpellTutor
{
	enum class Status
	{
		kMissing,   // not installed
		kStarting,  // installed, but no game is loaded yet or it isn't ready
		kOff,       // switched off in its own menu
		kBlocked,   // Don't Eat Spell Tomes keeps the tomes: Spell Tutor never gets to see one used up
		kFailed,    // its script didn't answer
		kWorking
	};

	void   Install();            // the game's data is loaded
	Status Now();                // any thread
	void   Tick(float a_delta);  // once a frame, main thread
	void   BeforeSave();
	void   Reset();              // before a game is loaded

	bool Ready();  // it can be asked now. Main thread, like all below

	// why it would send the player away (nullptr: it won't)
	const char* Refuses(const RE::TESObjectBOOK* a_book, const RE::SpellItem* a_spell);

	struct Study
	{
		float hours{ 0.0f };   // of the game's time (0: the book is only opened)
		float known{ -1.0f };  // learned bit by bit: how much so far, 0..1 (-1: it isn't)
	};
	Study StudyOf(const RE::TESObjectBOOK* a_book, const RE::SpellItem* a_spell);

	struct Answer
	{
		bool  learned{ false };
		bool  kept{ true };  // the tome is in the inventory again
		float known{ -1.0f };
		bool  studied{ true };  // (false: it was put away again, nothing happened)
	};
	// The game has just taught the spell from the tome, a_before of them were carried. The tome is taken out of the inventory, the
	// script gives it back or not. a_shown: it was studied in the hands (else the mod shows that its own way).
	void                  Ask(RE::TESObjectBOOK* a_book, RE::SpellItem* a_spell, int a_before, bool a_shown);
	std::optional<Answer> Answered();  // once
}
