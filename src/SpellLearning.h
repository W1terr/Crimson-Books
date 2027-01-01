#pragma once

#include "SpellTutor.h"

// The mod Immersive Spell Learning - DESTified: its script asks how long to study a tome, lets the time pass and teaches the spell when
// it has been studied long enough. Don't Eat Spell Tomes, which comes with it, tells it when a tome is used and keeps the tome. Here
// the book is taken out first; then the mod's script is called, asks its questions over the open book and decides everything by its
// own rules. In the hands pages turn instead of its animation and black screen. A tome whose spell is learned is used up.
// Another mod on top of Don't Eat Spell Tomes: the tome is opened in the hands, that mod is told as always, and the tome stays.
namespace SpellLearning
{
	enum class Status
	{
		kMissing,   // Don't Eat Spell Tomes isn't there
		kOther,     // it is, with some other mod (or none) to teach the spells
		kStarting,  // no game is loaded yet, or it isn't ready
		kFailed,    // its script didn't answer
		kWorking
	};

	void   Install();            // the game's data is loaded
	Status Now();                // any thread
	void   Tick(float a_delta);  // once a frame, main thread (not while a menu pauses the game)
	void   MenuChanged(const RE::BSFixedString& a_menu);  // opened or closed, any thread
	void   BeforeSave();
	void   Reset();              // before a game is loaded

	bool There();  // tomes are kept, somebody else teaches. Main thread, like all below
	bool Busy();   // the last tome isn't through yet

	float Known(const RE::TESObjectBOOK* a_book);  // how much of the spell has been studied, 0..1

	// A tome is used. a_shown: it is open in the hands. a_game: the game's own way to read it, should the script not be callable.
	void Ask(RE::TESObjectBOOK* a_book, RE::SpellItem* a_spell, bool a_shown, const std::function<void()>& a_game);
	bool Studying();  // no question is open, the time passes

	std::optional<SpellTutor::Answer> Answered();  // once
}
