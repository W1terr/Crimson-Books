#include "SpellLearning.h"

#include "ScriptTools.h"

#include <Windows.h>

#undef GetObject

namespace SpellLearning
{
	namespace
	{
		using namespace ScriptTools;

		constexpr auto kPlugin = "DEST_ISL.esp";
		constexpr auto kScript = "DEST_ISL_PlayerSpellLearningScript";

		constexpr float kLookEvery = 1.0f;
		constexpr float kStudies = 0.8f;    // seconds without a question: it studies
		constexpr float kPatience = 60.0f;  // ... it has got stuck (eight hours of study take it about fifteen)
		constexpr float kOthers = 2.0f;     // ... another mod has nothing more to say about the tome

		std::vector<RE::TESQuest*> quests;  // its plugin's
		bool                       keepsTomes{ false };
		bool                       failed{ false };  // (until the next game is loaded)
		std::atomic<Status>        status{ Status::kMissing };
		float                      lookIn{ 0.0f };

		enum class Step
		{
			kNone,
			kCalled,  // its script is called, and says when it is done
			kTold     // the game told whoever wants to know that a tome was used
		};
		struct Question
		{
			Step                 step{ Step::kNone };
			Script               script;
			RE::TESObjectBOOK*   book{ nullptr };
			RE::SpellItem*       spell{ nullptr };
			RE::ObjectRefHandle  container;  // the tome isn't the player's: it was read where it lies
			int                  before{ 0 };
			float                known{ 0.0f };
			float                quiet{ 0.0f };  // since the last question
			std::optional<float> animation;      // what its settings were
			std::optional<float> black;
		};
		Question                          question;
		std::optional<SpellTutor::Answer> answer;
		std::atomic<bool>                 asks{ false };  // a question was opened or answered
		int                               calls{ 0 };
		std::atomic<int>                  callDone{ 0 };

		RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

		Script Teacher()
		{
			for (const auto quest : quests) {
				if (const auto script = OnAlias(quest, kScript)) {
					return script;
				}
			}
			return {};
		}

		RE::TESGlobal* Global(const Script& a_script, const char* a_name) { return Property<RE::TESGlobal>(a_script, a_name); }

		Status Look()
		{
			if (!keepsTomes) {
				return Status::kMissing;
			}
			if (quests.empty()) {
				return Status::kOther;
			}
			if (failed) {
				return Status::kFailed;
			}
			const auto script = Teacher();
			return script && Global(script, "hoursStudiedTotal") && Global(script, "hoursToMaster") ? Status::kWorking : Status::kStarting;
		}

		void LookAgain()
		{
			const auto now = Look();
			if (status.exchange(now) != now) {
				constexpr const char* kNames[]{ "not installed", "not installed, but another mod keeps the spell tomes", "not ready yet", "its script didn't answer", "working" };
				logs::info("Immersive Spell Learning: {}", kNames[static_cast<std::size_t>(now)]);
			}
		}

		// its own animation and black screen: off while the book in the hands shows it
		void HoldShow()
		{
			const auto hold = [](const char* a_name, std::optional<float>& a_was) {
				if (const auto global = Global(question.script, a_name)) {
					a_was = std::exchange(global->value, 0.0f);
				}
			};
			hold("playAnim", question.animation);
			hold("fadeToBlack", question.black);
		}

		void ShowBack()
		{
			const auto back = [](const char* a_name, std::optional<float>& a_was) {
				const auto was = std::exchange(a_was, std::nullopt);
				if (const auto global = was ? Global(question.script, a_name) : nullptr) {
					global->value = *was;
				}
			};
			back("playAnim", question.animation);
			back("fadeToBlack", question.black);
		}

		// (that mod keeps every tome: the one that taught its spell goes here)
		bool UseUp()
		{
			const auto           player = Player();
			RE::TESObjectREFRPtr container = question.container.get();
			RE::TESObjectREFR*   from = player->GetItemCount(question.book) > 0 ? player : container.get();
			if (from) {
				from->RemoveItem(question.book, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			return question.before == 0 || player->GetItemCount(question.book) < question.before;
		}

		void End()
		{
			ShowBack();
			const auto         player = Player();
			const bool         called = question.step == Step::kCalled;
			SpellTutor::Answer result;
			result.learned = player->HasSpell(question.spell);
			if (result.learned) {
				result.kept = called ? !UseUp() : player->GetItemCount(question.book) >= question.before;
			} else {
				const float known = called ? Known(question.book) : 0.0f;
				result.studied = std::abs(known - question.known) > 0.001f;
				result.known = result.studied ? known : -1.0f;
			}
			logs::info("Immersive Spell Learning: {} {}{}", question.spell->GetName(), result.learned ? "learned" : result.studied ? "studied" : "not studied",
				result.learned ? result.kept ? ", the tome is kept" : ", the tome is used up" : result.studied ? std::format(", {:.0f}% is known", result.known * 100.0f) : "");
			answer = result;
			question = {};
		}
	}

	void Install()
	{
		keepsTomes = GetModuleHandleW(L"DontEatSpellTomes.dll") != nullptr;
		quests.clear();
		const auto data = RE::TESDataHandler::GetSingleton();
		if (const auto plugin = data && keepsTomes ? data->LookupModByName(kPlugin) : nullptr) {
			for (const auto quest : data->GetFormArray<RE::TESQuest>()) {
				if (quest && quest->GetFile(0) == plugin) {
					quests.push_back(quest);
				}
			}
		}
		LookAgain();
	}

	Status Now() { return status; }

	bool There()
	{
		LookAgain();
		return Now() != Status::kMissing;
	}

	bool Busy()
	{
		if (question.step == Step::kCalled && callDone == calls) {
			End();  // (in a menu that stops the clock)
		}
		return question.step != Step::kNone;
	}

	void MenuChanged(const RE::BSFixedString& a_menu)
	{
		if (a_menu == RE::MessageBoxMenu::MENU_NAME) {
			asks = true;
		}
	}

	float Known(const RE::TESObjectBOOK* a_book)
	{
		const auto script = Teacher();
		const auto studied = Property<RE::BGSListForm>(script, "LastSpellTome");
		const auto whole = Value(Global(script, "hoursToMaster"));
		if (!studied || !a_book || !studied->HasForm(a_book) || whole <= 0.0f) {
			return 0.0f;
		}
		return std::clamp(Value(Global(script, "hoursStudiedTotal")) / whole, 0.0f, 1.0f);
	}

	void Ask(RE::TESObjectBOOK* a_book, RE::SpellItem* a_spell, bool a_shown, const std::function<void()>& a_game)
	{
		answer.reset();
		question = {};
		question.book = a_book;
		question.spell = a_spell;
		question.before = Player()->GetItemCount(a_book);
		asks = false;
		LookAgain();
		if (Now() == Status::kWorking) {
			question.script = Teacher();
			question.known = Known(a_book);
			if (const auto ui = RE::UI::GetSingleton(); question.before == 0 && ui && ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME)) {
				RE::TESObjectREFRPtr container;
				RE::LookupReferenceByHandle(RE::ContainerMenu::GetTargetRefHandle(), container);
				if (container) {
					question.container = container->CreateRefHandle();
				}
			}
			if (a_shown) {
				HoldShow();
			}
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			const auto arguments = RE::MakeFunctionArguments(static_cast<RE::TESObjectBOOK*>(a_book), static_cast<RE::SpellItem*>(a_spell), static_cast<RE::TESObjectREFR*>(nullptr));
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> done(new Done(callDone, ++calls));
			if (vm->DispatchMethodCall(question.script, "OnSpellTomeRead", arguments, done)) {
				question.step = Step::kCalled;
				return;
			}
			logs::warn("Immersive Spell Learning: its script can't be called, the tome is read the game's way");
			ShowBack();
			failed = true;
			LookAgain();
		}
		question.step = Step::kTold;
		a_game();
	}

	bool Studying() { return question.step == Step::kCalled && callDone != calls && question.quiet > kStudies; }

	std::optional<SpellTutor::Answer> Answered() { return std::exchange(answer, std::nullopt); }

	void Tick(float a_delta)
	{
		if (!keepsTomes || !Player()) {
			return;
		}
		if (question.step == Step::kNone) {
			if ((lookIn -= a_delta) <= 0.0f) {
				lookIn = kLookEvery;
				LookAgain();
			}
			return;
		}
		const auto ui = RE::UI::GetSingleton();
		const bool open = ui && ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME);
		question.quiet = asks.exchange(false) || open ? 0.0f : question.quiet + a_delta;
		if (question.step == Step::kCalled) {
			if (callDone == calls) {
				End();
			} else if (question.quiet > kPatience) {
				logs::error("Immersive Spell Learning: its script doesn't come to an end. The next tomes are read its own way (until a game is loaded)");
				failed = true;
				End();
				LookAgain();
			}
		} else if (question.quiet > kOthers || Player()->HasSpell(question.spell)) {
			End();
		}
	}

	// (nothing of ours goes into the save)
	void BeforeSave() { ShowBack(); }

	void Reset()
	{
		ShowBack();
		question = {};
		answer.reset();
		failed = false;
		asks = false;
		lookIn = 0.0f;
		if (keepsTomes && !quests.empty()) {
			status = Status::kStarting;
		}
	}
}
