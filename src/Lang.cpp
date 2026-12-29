#include "Lang.h"

#include "Settings.h"

#include <nlohmann/json.hpp>

namespace Lang
{
	namespace
	{
		constexpr Language kLanguages[]{
			{ "english", "English", nullptr },
			{ "french", "Fran\xC3\xA7" "ais", nullptr },
			{ "german", "Deutsch", nullptr },
			{ "italian", "Italiano", nullptr },
			{ "spanish", "Espa\xC3\xB1ol", nullptr },
			{ "polish", "Polski", "Polish" },
			{ "russian", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9 (Russian)", "Cyrillic" },
			{ "japanese", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E (Japanese)", "Japanese" },
			{ "chinese", "\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87 (Traditional Chinese)", "Chinese" },
			{ "chinese_simplified", "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87 (Simplified Chinese)", "Chinese" },
			{ "ukrainian", "\xD0\xA3\xD0\xBA\xD1\x80\xD0\xB0\xD1\x97\xD0\xBD\xD1\x81\xD1\x8C\xD0\xBA\xD0\xB0 (Ukrainian)", "Cyrillic" },
			{ "portuguese_brazil", "Portugu\xC3\xAAs (Brasil)", nullptr },
			{ "korean", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4 (Korean)", "Korean" },
			{ "turkish", "T\xC3\xBCrk\xC3\xA7" "e (Turkish)", "Turkish" },
		};

		using Table = std::map<std::string, std::string, std::less<>>;

		std::mutex                                       lock;    // reading a table
		std::array<Table, std::size(kLanguages)>         tables;  // each is read once, when its language is first chosen
		std::array<bool, std::size(kLanguages)>          read{ true };
		std::atomic<std::size_t>                         current{ 0 };

		std::string GameLanguage()
		{
			auto* const setting = RE::GetINISetting("sLanguage:General");
			std::string language = setting && setting->GetType() == RE::Setting::Type::kString && setting->GetString() ? setting->GetString() : "english";
			std::ranges::transform(language, language.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return language;
		}

		Table ReadTable(const Language& a_language)
		{
			Table      table;
			const auto path = Settings::Path().parent_path() / "CrimsonBooks" / "lang" / std::format("{}.json", a_language.id);
			try {
				std::ifstream file(path);
				if (!file) {
					throw std::runtime_error("not found");
				}
				const auto texts = nlohmann::json::parse(file);
				for (const auto& [english, text] : texts.items()) {
					if (text.is_string() && !text.get_ref<const std::string&>().empty()) {
						table.emplace(english, text.get<std::string>());
					}
				}
				logs::info("Language: {} ({} texts)", a_language.id, table.size());
			} catch (const std::exception& error) {
				logs::error("Language: lang\\{}.json can't be read ({}), the texts stay in English", a_language.id, error.what());
				table.clear();
			}
			return table;
		}
	}

	std::span<const Language> All() { return kLanguages; }

	const Language& Current() { return kLanguages[current]; }

	void Set(std::string_view a_id)
	{
		std::scoped_lock  guard(lock);
		const std::string id = a_id == "auto" ? GameLanguage() : std::string(a_id);
		const auto        found = std::ranges::find_if(kLanguages, [&](const Language& a_language) { return id == a_language.id; });
		const std::size_t index = found != std::end(kLanguages) ? static_cast<std::size_t>(found - std::begin(kLanguages)) : 0;
		if (!read[index]) {
			tables[index] = ReadTable(kLanguages[index]);
			read[index] = true;
		}
		current = index;
	}

	const char* T(const char* a_english)
	{
		const auto& table = tables[current];
		const auto  text = table.find(std::string_view(a_english));
		return text != table.end() ? text->second.c_str() : a_english;
	}
}
