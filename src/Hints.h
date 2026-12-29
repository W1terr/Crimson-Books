#pragma once

#include "Pages.h"

// The control hints on the screen while something is read: which keys turn the page, zoom, change the view. The strip is
// drawn by the page setter in the game's own font and shown by SKSE Menu Framework (Menu.cpp), if that is installed.
namespace Hints
{
	// main thread
	void Set(const std::vector<Pages::Hint>& a_hints);
	void Fade(bool a_shown, float a_delta);
	void Hide();

	// Are they still drawn? Watch: from now on; Lost: a second's frames went by and nothing asked for them (never without SKSE
	// Menu Framework). Seen: they were asked for (any thread).
	void Watch();
	bool Lost();
	void Seen();

	float Alpha();  // any thread: how much is seen now (0 too when the game stands still)
}
