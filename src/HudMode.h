#pragma once

// The game's HUD while something is read: only what it has to tell is left (messages, quests, hints, subtitles). It has a mode
// of its own for that, which mods' HUDs know too. Nothing that tells the player something is ever hidden.
namespace HudMode
{
	void Install();  // data loaded

	void Set(bool a_reading);  // any thread
	void Tick();               // once a frame, main thread
}
