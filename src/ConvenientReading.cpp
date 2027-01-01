#include "ConvenientReading.h"

#include "Settings.h"

namespace ConvenientReading
{
	namespace
	{
		std::atomic_bool there{ false };
	}

	bool There() { return there; }

	std::optional<Look> Read()
	{
		// (Data, from Data\SKSE\Plugins)
		std::ifstream file(Settings::Path().parent_path().parent_path().parent_path() / "Convenient Reading.ini", std::ios::binary);
		there = file.good();
		if (!there) {
			return std::nullopt;
		}
		const std::string text{ std::istreambuf_iterator<char>(file), {} };
		return Parse(text);
	}
}
