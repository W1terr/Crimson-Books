#pragma once

// The mod Easy2Read (2.0 and later) shows the text of a book in a plain font over the game's Book Menu. That menu never opens
// here, so the mod is told so and drawn without it: its window, its keys, its settings, over the book in the hands.
namespace EasyText
{
	void Install();  // all plugins loaded: before Easy2Read hooks the Book Menu

	void Register();  // the game's data is loaded: our menu it is drawn in

	bool There();  // installed; any thread
	bool Works();  // ... and nothing was wrong with it so far

	bool          Ready();                       // when a reading starts: is it there, and which keys does it have now
	std::uint32_t Key(RE::INPUT_DEVICE a_device);  // as the game's button events have it, 0 = none

	// main thread
	bool Open(RE::TESObjectBOOK* a_book, const std::string& a_text, RE::INPUT_DEVICE a_device);
	void Close();
	bool IsOpen();
	void DrawElsewhere();  // each frame, from SKSE Menu Framework: when our menu isn't drawn
}
