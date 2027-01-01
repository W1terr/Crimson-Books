#pragma once

// Scripts hear of the game's Book Menu through SKSE: OnMenuOpen / OnMenuClose, or they ask UI.IsMenuOpen. That menu never opens here, so
// a mod that reads books aloud never heard that one was closed. SKSE is told when a book in the hands is opened and closed, and its
// question is answered with yes in between. Only SKSE: other DLLs that hear of this menu reach for the menu itself.
namespace BookEvents
{
	void Install();  // with the other hooks at the start of game functions

	// main thread
	void Opened();
	void Closed();
	bool IsOpen();
	void Forget();  // a game is loaded
}
