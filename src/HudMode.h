#pragma once

// The game's HUD while something is read: only what it has to tell is left (messages, quests, hints, subtitles). It has a mode
// of its own for that, which mods' HUDs know too. Nothing that tells the player something is ever hidden.
namespace HudMode
{
	void Install();  // data loaded

	// the mod Better Third Person Selection: installed, and it can be told to hide
	bool SelectionThere();
	bool SelectionWorks();

	void Set(bool a_reading, float a_shown);  // a_shown: 1 = all of it is seen, 0 = only what it has to tell; any thread
	void Tick();                               // once a frame, main thread
}
