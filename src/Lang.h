#pragma once

// The menu's texts and the key hints in other languages. English is built in (the English texts are the keys), the others
// come from Data\SKSE\Plugins\CrimsonBooks\lang\<language>.json. Any thread: a table once read stays where it is.
namespace Lang
{
	struct Language
	{
		const char* id;      // file name, same names as Skyrim's sLanguage
		const char* name;    // shown in the language list
		const char* glyphs;  // SKSE Menu Framework "Character Glyphs" option the language needs, nullptr if the default font has its letters
	};

	std::span<const Language> All();
	const Language&           Current();

	// "auto" = the game's language; unknown ids fall back to English
	void Set(std::string_view a_id);

	// translation of an English text, the text itself if there is none
	const char* T(const char* a_english);
}
