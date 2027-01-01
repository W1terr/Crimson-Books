#include "Settings.h"

#include <nlohmann/json.hpp>

namespace Settings
{
	namespace
	{
		using json = nlohmann::json;

		Values     values;
		Values     saved;
		std::mutex lock;

		template <class T>
		void Read(const json& a_obj, const char* a_key, T& a_value)
		{
			if (const auto it = a_obj.find(a_key); it != a_obj.end()) {
				try {
					a_value = it->get<T>();
				} catch (const std::exception& e) {
					logs::warn("settings: '{}' ignored ({})", a_key, e.what());
				}
			}
		}

		template <class F>
		void Fields(Values& a_v, F&& a_fn)
		{
			a_fn("enabled", a_v.enabled);
			a_fn("books", a_v.books);
			a_fn("notes", a_v.notes);
			a_fn("tomes", a_v.tomes);
			a_fn("fromInventory", a_v.fromInventory);
			a_fn("backToInventory", a_v.backToInventory);
			a_fn("tomeToInventory", a_v.tomeToInventory);
			a_fn("hideHud", a_v.hideHud);
			a_fn("firstPerson", a_v.firstPerson);
			a_fn("lookAround", a_v.lookAround);
			a_fn("leftShoulder", a_v.leftShoulder);
			a_fn("adjustCamera", a_v.adjustCamera);
			a_fn("cameraBooks", a_v.cameraBooks);
			a_fn("cameraNotes", a_v.cameraNotes);
			a_fn("cameraTomes", a_v.cameraTomes);
			a_fn("leftHand", a_v.leftHand);
			a_fn("animationSpeed", a_v.animationSpeed);
			a_fn("flipNotes", a_v.flipNotes);
			a_fn("lightSpell", a_v.lightSpell);
			a_fn("lightPower", a_v.lightPower);
			a_fn("putBack", a_v.putBack);
			a_fn("showHints", a_v.showHints);
			a_fn("hintHeight", a_v.hintHeight);
			a_fn("hintSize", a_v.hintSize);
			a_fn("padButtons", a_v.padButtons);
			a_fn("dropWhenHit", a_v.dropWhenHit);
			a_fn("readyWeapons", a_v.readyWeapons);
			a_fn("spellTutor", a_v.spellTutor);
			a_fn("spellLearning", a_v.spellLearning);
			a_fn("convenientReading", a_v.convenientReading);
			a_fn("scholarsHabit", a_v.scholarsHabit);
			a_fn("scholarsGlint", a_v.scholarsGlint);
			a_fn("language", a_v.language);
			a_fn("debugLog", a_v.debugLog);
		}

		float Step(float a_value, float a_step, float a_min, float a_max)
		{
			return std::clamp(std::round(a_value / a_step) * a_step, a_min, a_max);
		}

		void Clamp(Values& a_v)
		{
			a_v.hintHeight = Step(a_v.hintHeight, 0.01f, 0.05f, 0.98f);
			a_v.hintSize = Step(a_v.hintSize, 0.05f, 0.5f, 2.0f);
			a_v.padButtons = std::clamp(a_v.padButtons, 0, 2);
			a_v.lookAround = Step(a_v.lookAround, 0.05f, 0.0f, 1.5f);
			for (const auto height : { &a_v.cameraBooks, &a_v.cameraNotes, &a_v.cameraTomes }) {
				*height = Step(*height, 1.0f, -60.0f, 60.0f);
			}
			a_v.animationSpeed = Step(a_v.animationSpeed, 0.05f, 0.3f, 3.0f);
			a_v.lightPower = Step(a_v.lightPower, 0.05f, 0.2f, 2.0f);
		}

		// floats written as the menu shows them (0.65, not 0.6500000357627869)
		double Rounded(float a_value)
		{
			return std::round(static_cast<double>(a_value) * 1000.0) / 1000.0;
		}

		void ApplyLogLevel()
		{
			spdlog::set_level(values.debugLog ? spdlog::level::debug : spdlog::level::info);
			spdlog::flush_on(values.debugLog ? spdlog::level::debug : spdlog::level::info);
		}
	}

	// Data\SKSE\Plugins as the game sees it: from the game's own folder, not our DLL's path (under Mod Organizer the
	// DLL's path is its real mod folder, and a file written there would bypass the virtual Data folder and overwrite).
	std::filesystem::path Path()
	{
		static const std::filesystem::path path = [] {
			wchar_t    buffer[MAX_PATH]{};
			const auto game = GetModuleFileNameW(nullptr, buffer, MAX_PATH) > 0 ? std::filesystem::path(buffer).parent_path() :
			                                                                       std::filesystem::current_path();
			return game / "Data" / "SKSE" / "Plugins" / "CrimsonBooks_User.json";
		}();
		return path;
	}

	std::string Text(const std::filesystem::path& a_path)
	{
		const auto text = a_path.u8string();
		return { reinterpret_cast<const char*>(text.data()), text.size() };
	}

	void Load()
	{
		std::scoped_lock guard(lock);
		const auto       path = Path();
		std::ifstream    file(path);
		if (!file) {
			logs::info("No settings file at {}, using the defaults", Text(path));
		} else {
			try {
				const auto root = json::parse(file);
				Fields(values, [&](const char* a_key, auto& a_value) { Read(root, a_key, a_value); });
				Clamp(values);
				logs::info("Settings loaded from {}", Text(path));
			} catch (const std::exception& e) {
				logs::error("Settings file {} is broken ({}), using the defaults", Text(path), e.what());
				values = {};
			}
		}
		saved = values;
		ApplyLogLevel();
	}

	void Save()
	{
		std::scoped_lock guard(lock);
		Clamp(values);
		ApplyLogLevel();
		if (values == saved) {
			return;
		}
		json root;
		Fields(values, [&](const char* a_key, auto& a_value) {
			if constexpr (std::is_same_v<std::remove_cvref_t<decltype(a_value)>, float>) {
				root[a_key] = Rounded(a_value);
			} else {
				root[a_key] = a_value;
			}
		});
		const auto      path = Path();
		std::error_code error;
		std::filesystem::create_directories(path.parent_path(), error);
		std::ofstream file(path, std::ios::trunc);
		if (!file) {
			logs::error("Can't write {}", Text(path));
			return;
		}
		file << root.dump(2);
		saved = values;
		logs::info("Settings saved");
	}

	Values&     Get() { return values; }
	std::mutex& Lock() { return lock; }

	Values Copy()
	{
		std::scoped_lock guard(lock);
		return values;
	}
}
