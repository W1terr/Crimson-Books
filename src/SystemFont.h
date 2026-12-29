#pragma once

#include "Typeset.h"

// Windows' own font for a language, for key hints in letters the game's fonts don't have (Korean in an English game).
// The worker thread of Pages.cpp only.
namespace SystemFont
{
	const Typeset::Font* Get(const std::string& a_language);  // its letters are read when first used
}
