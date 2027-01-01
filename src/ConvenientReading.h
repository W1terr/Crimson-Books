#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

// The mod Convenient Reading UI: its book.swf puts the text of every book and note into a size of its own (Convenient Reading.ini) and
// draws it in brown ink. Its font is the game's book font, whatever font mod gives that, as on our pages.
namespace ConvenientReading
{
	struct Look
	{
		float         book{ 18.0f };  // (the sizes its book.swf has without the ini)
		float         note{ 18.0f };
		std::uint32_t ink{ 0xE510141B };  // R, G, B, A from the low byte: #1B1410, a little see-through
	};

	// The .ini read as its book.swf does it: the first line with that name counts, whatever section it is in
	inline float Size(std::string_view a_ini, std::string_view a_name, float a_else)
	{
		const auto trim = [](std::string_view a_text) {
			const auto from = a_text.find_first_not_of(" \t\r");
			return from == std::string_view::npos ? std::string_view{} : a_text.substr(from, a_text.find_last_not_of(" \t\r") - from + 1);
		};
		while (!a_ini.empty()) {
			const auto end = a_ini.find('\n');
			const auto line = a_ini.substr(0, end);
			a_ini = end == std::string_view::npos ? std::string_view{} : a_ini.substr(end + 1);
			const auto equals = line.find('=');
			if (equals == std::string_view::npos || line.starts_with('#') || line.starts_with('[') || trim(line.substr(0, equals)) != a_name) {
				continue;
			}
			const auto text = trim(line.substr(equals + 1));
			float      size = 0.0f;
			const auto read = std::from_chars(text.data(), text.data() + text.size(), size);
			return read.ec == std::errc{} && size > 0.0f ? std::clamp(size, 6.0f, 60.0f) : a_else;
		}
		return a_else;
	}

	inline Look Parse(std::string_view a_ini)
	{
		Look look;
		look.book = Size(a_ini, "iBookFontSize", look.book);
		look.note = Size(a_ini, "iNoteFontSize", look.note);
		return look;
	}

	bool                There();  // any thread, from the last Read on
	std::optional<Look> Read();   // the .ini as it is now (none: the mod isn't installed)
}
