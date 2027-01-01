#pragma once

// The mod A Scholar's Habit: who sits and reads a book for some seconds gets a bonus by its subject and the place ("Focused"), and has a
// thought when it is closed. Its script decides all of that. It follows the game's Book Menu, which never opens here: BookEvents tells
// it that a book is opened and closed, and here it is told which one, and its thought cloud (a movie it puts into that menu) is shown.
// It also wants the controls for "activate" switched on all the while (see DisableControls in Reader.cpp).
namespace ScholarsHabit
{
	enum class Status
	{
		kMissing,
		kStarting,  // no game is loaded yet
		kFailed,    // its script didn't hear of the book
		kWorking
	};

	void   Install();  // the game's data is loaded
	Status Now();      // any thread
	bool   Wanted();   // it is there and the patch is switched on

	// main thread
	void Opened(RE::TESObjectBOOK* a_book);  // the book is open in the hands (after BookEvents::Opened)
	void Closed();
	void Tick(float a_delta);  // once a frame (not while a menu pauses the game)
	bool Earned();             // once: this book has just given its bonus
	void Reset();              // before a game is loaded
}
