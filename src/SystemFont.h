#pragma once

#include "Typeset.h"

// Windows' own fonts, for letters the game's fonts don't have (Korean in an English game).
// The worker thread of Pages.cpp only.
namespace SystemFont
{
	const Typeset::Font* Get(const std::string& a_language);  // its letters are read when first used

	// the one for this text: by its letters, and where those don't tell by the language ("JAPANESE", "japanese")
	const Typeset::Font* For(std::u32string_view a_text, std::string a_language);
}
