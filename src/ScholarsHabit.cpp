#include "ScholarsHabit.h"

#include "ScriptTools.h"
#include "Settings.h"

#undef GetObject

namespace ScholarsHabit
{
	namespace
	{
		using namespace ScriptTools;
		using Clock = std::chrono::steady_clock;

		constexpr auto       kPlugin = "AScholarsHabit.esp";
		constexpr auto       kScript = "ASH_Player";
		constexpr RE::FormID kQuest = 0x800;
		constexpr auto       kMenu = "CrimsonBooksThought";

		constexpr float kLookEvery = 1.0f;
		constexpr float kAskEvery = 0.1f;  // ... while something is read
		constexpr float kPatience = 5.0f;  // seconds until its script must have heard of the book
		constexpr float kFps = 30.0f;      // its movie's
		constexpr int   kOff = 9;          // frames the cloud may be off before it is put right

		RE::TESQuest*               quest{ nullptr };
		std::vector<RE::SpellItem*> bonuses;
		std::atomic<Status>         status{ Status::kMissing };
		bool                        failed{ false };
		float                       lookIn{ 0.0f };

		struct Reading
		{
			bool  open{ false };
			bool  heard{ false };
			bool  counted{ false };  // the cloud was there
			bool  earned{ false };
			float waited{ 0.0f };
		};
		Reading                        reading;
		bool                           earned{ false };
		bool                           cloudWanted{ false };
		std::atomic<Clock::time_point> opened{};  // its script counts from there

		Script Its() { return OnAlias(quest, kScript); }

		// one of the script's own notes
		bool Says(const Script& a_script, const char* a_name)
		{
			const auto* value = a_script ? a_script->GetVariable(a_name) : nullptr;
			return value && value->IsBool() && value->GetBool();
		}

		void LookAgain()
		{
			const auto now = !quest ? Status::kMissing : failed ? Status::kFailed : Its() ? Status::kWorking : Status::kStarting;
			if (status.exchange(now) != now) {
				constexpr const char* kNames[]{ "not installed", "not ready yet", "its script didn't hear of the book", "working" };
				logs::info("A Scholar's Habit: {}", kNames[static_cast<std::size_t>(now)]);
			}
		}

		// ---- the thought cloud: its own movie, in the same corner. It fills in the time chosen in its installer, shines and fades

		const char* Movie()
		{
			constexpr std::array<std::pair<const char*, const char*>, 2> kPlaces{ { { "exported/AScholarsHabit/Thought", "Interface\\exported\\AScholarsHabit\\Thought.swf" },
				{ "AScholarsHabit/Thought", "Interface\\AScholarsHabit\\Thought.swf" } } };
			for (const auto& [name, path] : kPlaces) {
				if (RE::BSResourceNiBinaryStream(path).good()) {
					return name;
				}
			}
			return nullptr;
		}

		// no keys, and the game goes on behind it
		class CloudMenu : public RE::IMenu
		{
		public:
			CloudMenu()
			{
				menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving);
				const auto scaleform = RE::BSScaleformManager::GetSingleton();
				const auto name = Movie();
				if (!scaleform || !name || !scaleform->LoadMovie(this, uiMovie, name) || !uiMovie) {
					logs::warn("A Scholar's Habit: its thought cloud can't be loaded ({})", name ? name : "the file is missing");
					uiMovie.reset();
				}
			}

			static RE::IMenu* Create() { return new CloudMenu(); }

			void AdvanceMovie(float a_interval, std::uint32_t) override
			{
				if (!uiMovie) {
					return;
				}
				uiMovie->Advance(a_interval);
				// (it began before the cloud was there, and its script doesn't wait while the game is paused)
				const float since = std::chrono::duration<float>(Clock::now() - opened.load()).count();
				const int   last = static_cast<int>(uiMovie->GetFrameCount()) - 1;
				const int   wanted = std::min(static_cast<int>(since * kFps), last);
				const int   shown = static_cast<int>(uiMovie->GetCurrentFrame());
				if (wanted >= 0 && shown < last && std::abs(wanted - shown) > kOff) {
					const RE::GFxValue frame{ static_cast<double>(wanted + 1) };
					uiMovie->Invoke("_root.gotoAndPlay", nullptr, &frame, 1);
				}
			}
		};

		void ShowCloud(bool a_show)
		{
			if (std::exchange(cloudWanted, a_show) != a_show) {
				if (const auto queue = RE::UIMessageQueue::GetSingleton()) {
					queue->AddMessage(kMenu, a_show ? RE::UI_MESSAGE_TYPE::kShow : RE::UI_MESSAGE_TYPE::kHide, nullptr);
				}
			}
		}
	}

	void Install()
	{
		const auto data = RE::TESDataHandler::GetSingleton();
		const auto plugin = data ? data->LookupModByName(kPlugin) : nullptr;
		quest = plugin ? data->LookupForm<RE::TESQuest>(kQuest, kPlugin) : nullptr;
		bonuses.clear();
		if (quest) {
			for (const auto spell : data->GetFormArray<RE::SpellItem>()) {
				if (spell && spell->GetFile(0) == plugin) {
					bonuses.push_back(spell);
				}
			}
			if (const auto ui = RE::UI::GetSingleton()) {
				ui->Register(kMenu, CloudMenu::Create);
			}
		}
		LookAgain();
	}

	Status Now() { return status; }

	bool Wanted() { return quest && Settings::One(&Settings::Values::scholarsHabit); }

	void Opened(RE::TESObjectBOOK* a_book)
	{
		reading = {};
		earned = false;
		auto       script = a_book && Wanted() ? Its() : Script{};
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!script || !vm) {
			return;
		}
		opened = Clock::now();
		reading.open = true;
		lookIn = 0.0f;
		// (powerofthree's Papyrus Extender sends it this from inside the game's Book Menu)
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
		const auto arguments = RE::MakeFunctionArguments(static_cast<RE::TESObjectBOOK*>(a_book));
		if (!vm->DispatchMethodCall(script, "OnBookRead", arguments, none)) {
			logs::warn("A Scholar's Habit: its script can't be told which book is read");
		}
	}

	void Closed()
	{
		if (std::exchange(reading.open, false)) {
			logs::info("A Scholar's Habit: {}", reading.earned ? "the book has given its bonus" : reading.counted ? "the book was closed before it gave a bonus" : "this reading didn't count");
		}
		ShowCloud(false);
	}

	void Tick(float a_delta)
	{
		if (!quest) {
			return;
		}
		reading.waited += a_delta;
		if ((lookIn -= a_delta) > 0.0f) {
			return;
		}
		lookIn = reading.open ? kAskEvery : kLookEvery;
		if (!reading.open) {
			LookAgain();
			return;
		}
		const auto script = Its();
		const bool heard = Says(script, "opened");
		if (heard && !std::exchange(reading.heard, true)) {
			failed = false;
			LookAgain();
		} else if (!reading.heard && reading.waited > kPatience && !std::exchange(failed, true)) {
			LookAgain();
		}
		const bool counts = heard && Says(script, "cloudShown") && !Says(script, "rejected");
		reading.counted = reading.counted || counts;
		ShowCloud(counts);
		if (!reading.earned && counts && Says(script, "dispatched") && !Says(script, "busy")) {
			const auto player = RE::PlayerCharacter::GetSingleton();
			if (player && std::ranges::any_of(bonuses, [&](const auto a_spell) { return player->HasSpell(a_spell); })) {
				reading.earned = true;
				earned = true;
			}
		}
	}

	bool Earned() { return std::exchange(earned, false); }

	void Reset()
	{
		ShowCloud(false);
		reading = {};
		earned = false;
		failed = false;
		lookIn = 0.0f;
		if (quest) {
			status = Status::kStarting;
		}
	}
}
