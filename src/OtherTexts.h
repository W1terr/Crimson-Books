#pragma once

// Books of other mods whose text isn't in the game's data: the mod writes it when the game's Book Menu asks for the text of the
// page (Alchemist's Journal: the ingredients the player knows). That menu never opens here, so the mod is asked the same way
// without it.
namespace OtherTexts
{
	void Install();  // data loaded

	bool There();  // such a mod is installed; any thread
	bool Works();

	bool Is(std::string_view a_description);  // only a mark for the mod that writes the text

	// The text, as the mod would give it to the Book Menu; nullopt: it didn't answer. Main thread.
	std::optional<std::string> Ask(const std::string& a_description, bool a_note);
}
