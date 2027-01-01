#pragma once

// Books, notes, letters and treasure maps taken into the hands. Opening a book (from the world or the
// inventory) goes through the game's Book Menu opener, which is held back: the right hand takes the item from behind
// the back (or the hands take it from where it lies), both hands hold it as the animation files have it (a letter, an
// open book), the camera comes in from above in 3rd person. The Book Menu never opens: the item's model is ours, its pages
// are set by Pages, the keys are taken before the game sees them. A note's next page: the hands turn it over.
namespace Reader
{
	void InstallHooks();  // SKSE load
	void OnDataLoaded();  // animation files, page setting, event sinks
	void OnInputLoaded();
	void Reset();         // before a game load / a new game

	void BeforeSave();
	void AfterLoad();
	void ReadAnimations();   // the menu's button: the animation files again, once the hands are free
}
