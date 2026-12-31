#pragma once

#include "Typeset.h"

namespace Strips
{
	// a strip of text for the screen: the control hints
	struct Key
	{
		std::string name;  // written in a box where there is no icon
		std::string icon;  // a file of the mod ImGui Icons, without ".png"

		bool operator==(const Key&) const = default;
	};

	struct Hint
	{
		std::vector<Key> keys;
		std::string      text;
		std::string      more;  // behind it: "(hold)"

		bool operator==(const Hint&) const = default;
	};

	// the key's icon by its file name, or nullptr
	using FindIcon = std::function<std::shared_ptr<const Picture::Image>(const std::string&)>;

	// a text in the language of the menu
	using Translate = std::function<std::string(const std::string&)>;

	// One picture, a_size pixels the letters' height, broken into lines at a_width (empty: no width). Where the game's font lacks
	// letters of the language, all of it is written in a_other; can't that either, it stays in English.
	Typeset::Canvas Draw(const Typeset::Fonts& a_fonts, const std::vector<Hint>& a_hints, const FindIcon& a_icon, float a_size, int a_width,
		const Translate& a_translate = {}, const Typeset::Font* a_other = nullptr);
}
