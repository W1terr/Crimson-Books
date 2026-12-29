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

		bool operator==(const Hint&) const = default;
	};

	// the key's icon by its file name, or nullptr
	using FindIcon = std::function<std::shared_ptr<const Picture::Image>(const std::string&)>;

	// one picture, a_size pixels the letters' height, broken into lines at a_width (empty: no width)
	Typeset::Canvas Draw(const Typeset::Fonts& a_fonts, const std::vector<Hint>& a_hints, const FindIcon& a_icon, float a_size, int a_width);
}
