#include "SpellTutor.h"

#include "ScriptTools.h"
#include "TutorRules.h"

#include <Windows.h>

#undef GetObject

namespace SpellTutor
{
	namespace
	{
		using namespace ScriptTools;

		constexpr auto kScript = "st_SpellTutorScript";
		constexpr auto kMenuScript = "st_MCMmenuScript";
		constexpr auto kListens = "Active";  // the script's state while the inventory is open: only then it looks at tomes

		constexpr float kLookEvery = 1.0f;
		constexpr float kHearsWithin = 5.0f;     // seconds the script has to begin,
		constexpr float kAnswersWithin = 15.0f;  // ... to be done
		constexpr float kSettles = 2.0f;         // sent as an event there is no word that it is done: it takes far less

		struct Globals
		{
			RE::TESGlobal*                learn{ nullptr };  // 0 at once, 1 by chance, 2 bit by bit
			RE::TESGlobal*                unlearn{ nullptr };
			RE::TESGlobal*                disable{ nullptr };
			RE::TESGlobal*                visual{ nullptr };  // the screen goes black and the character reads: our book does that
			RE::TESGlobal*                time{ nullptr };
			RE::TESGlobal*                timeBase{ nullptr };
			RE::TESGlobal*                timeLevel{ nullptr };
			RE::TESGlobal*                timePerk{ nullptr };
			RE::TESGlobal*                timeSkill{ nullptr };
			RE::TESGlobal*                timeMin{ nullptr };
			RE::TESGlobal*                reqPerk{ nullptr };
			RE::TESGlobal*                reqSkill{ nullptr };
			RE::TESGlobal*                reqMagicka{ nullptr };
			std::array<RE::TESGlobal*, 5> perk{};
			std::array<RE::TESGlobal*, 5> skill{};
		};
		Globals       globals;
		RE::TESQuest* quest{ nullptr };
		RE::TESQuest* menuQuest{ nullptr };
		bool          keepsTomes{ false };  // Don't Eat Spell Tomes is there
		bool          failed{ false };      // (until the next game is loaded)

		std::atomic<Status> status{ Status::kMissing };
		float               lookIn{ 0.0f };
		bool                loaded{ true };  // a game was, and it hasn't been looked at yet

		enum class Step
		{
			kNone,
			kCalled,  // called, and it says when it is done
			kSent,    // sent as an event: it has to begin
			kSettles  // ... and has begun
		};
		struct Question
		{
			Step                 step{ Step::kNone };
			Script               script;
			RE::TESObjectBOOK*   book{ nullptr };
			RE::SpellItem*       spell{ nullptr };
			int                  before{ 0 };
			float                time{ 0.0f };
			std::optional<float> visual;  // what st_Visual was
		};
		Question              question;
		std::optional<Answer> answer;
		int                   calls{ 0 };
		std::atomic<int>      callDone{ 0 };

		RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

		bool InventoryOpen()
		{
			const auto ui = RE::UI::GetSingleton();
			return ui && (ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) || ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME) || ui->IsMenuOpen(RE::FavoritesMenu::MENU_NAME));
		}

		// it is on the quest's alias for the player
		Script Teacher()
		{
			return OnAlias(quest, kScript);
		}

		Script Menu() { return Find(static_cast<RE::VMTypeID>(RE::FormType::Quest), menuQuest, kMenuScript); }

		// An item that goes into a container is none the script looks at, in whatever state it is. It has a box of its own for that.
		RE::TESObjectREFR* Box() { return Property<RE::TESObjectREFR>(Menu(), "RefreshBox"); }

		// the script sets it as soon as it has to do with a tome
		RE::BSScript::Variable* Begun(const Script& a_script) { return a_script ? a_script->GetVariable("LearnStarted") : nullptr; }

		bool ByProgress() { return static_cast<int>(Value(globals.learn)) == 2; }

		TutorRules::Ways Ways()
		{
			TutorRules::Ways ways;
			ways.needsPerk = Value(globals.reqPerk) != 0.0f;
			ways.needsSkill = Value(globals.reqSkill) != 0.0f;
			ways.needsMagicka = Value(globals.reqMagicka) != 0.0f;
			for (std::size_t i = 0; i < 5; ++i) {
				ways.perkFor[i] = Value(globals.perk[i]);
				ways.skillFor[i] = Value(globals.skill[i]);
			}
			ways.timeBase = Value(globals.timeBase);
			ways.timeLevel = Value(globals.timeLevel);
			ways.timePerk = Value(globals.timePerk);
			ways.timeSkill = Value(globals.timeSkill);
			ways.timeLeast = Value(globals.timeMin);
			return ways;
		}

		TutorRules::Student StudentOf(const RE::SpellItem* a_spell)
		{
			TutorRules::Student student;
			const auto          player = Player();
			const auto          values = player->AsActorValueOwner();
			if (const auto effect = a_spell->effects.empty() || !a_spell->effects[0] ? nullptr : a_spell->effects[0]->baseEffect) {
				student.level = effect->GetMinimumSkillLevel();
				if (const auto skill = effect->GetMagickSkill(); skill != RE::ActorValue::kNone) {
					student.skill = values->GetActorValue(skill);
				}
			}
			student.perk = a_spell->data.castingPerk && player->HasPerk(a_spell->data.castingPerk);
			student.magicka = values->GetActorValue(RE::ActorValue::kMagicka);
			student.cost = static_cast<int>(a_spell->CalculateMagickaCost(player));
			return student;
		}

		Status Look()
		{
			if (!quest) {
				return Status::kMissing;
			}
			if (keepsTomes) {
				return Status::kBlocked;
			}
			if (failed) {
				return Status::kFailed;
			}
			if (Value(globals.disable) != 0.0f) {
				return Status::kOff;
			}
			return quest->IsRunning() && Begun(Teacher()) && Box() ? Status::kWorking : Status::kStarting;
		}

		void LookAgain()
		{
			const auto now = Look();
			if (status.exchange(now) != now) {
				constexpr const char* kNames[]{ "not installed", "not ready yet", "switched off in its menu", "not used: Don't Eat Spell Tomes keeps the tomes",
					"its script didn't answer", "working" };
				logs::info("Spell Tutor: {}", kNames[static_cast<std::size_t>(now)]);
			}
		}

		void VisualBack()
		{
			if (const auto was = std::exchange(question.visual, std::nullopt); was && globals.visual) {
				globals.visual->value = *was;
			}
		}

		void Listen(const Script& a_script, bool a_on)
		{
			if (a_on || !InventoryOpen()) {  // (else the script has it that way itself)
				a_script->currentState = a_on ? kListens : "";
			}
		}

		void End()
		{
			VisualBack();
			if (const auto begun = Begun(question.script)) {
				begun->SetBool(false);  // (it would take the next tome used for one just learned)
			}
			if (question.script) {
				Listen(question.script, false);
			}
			const auto player = Player();
			const int  left = player ? player->GetItemCount(question.book) : 0;
			answer = Answer{ player && player->HasSpell(question.spell), left >= question.before, ByProgress() ? TutorRules::Progress(question.book->GetName()) : -1.0f };
			logs::info("Spell Tutor: {} {} after {:.2f} s, the tome is {} ({} left)", question.spell->GetName(), answer->learned ? "learned" : "not learned", question.time,
				answer->kept ? "kept" : "gone", left);
			question = {};
		}

		// (the game has taught the spell already: it stays that way. The next tomes are left to Spell Tutor alone.)
		void GiveUp(const char* a_why)
		{
			failed = true;
			logs::error("Spell Tutor: {}. This spell is learned without it, the next tomes are read its own way (until a game is loaded)", a_why);
			End();
			LookAgain();
		}

		RE::BSScript::IFunctionArguments* Arguments(RE::TESObjectBOOK* a_book)
		{
			// (the item, how many, its reference, where it went: none, it is used up)
			return RE::MakeFunctionArguments(static_cast<RE::TESForm*>(a_book), 1, static_cast<RE::TESObjectREFR*>(nullptr), static_cast<RE::TESObjectREFR*>(nullptr));
		}

		void Send()
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			Listen(question.script, true);
			vm->SendEvent(question.script->GetHandle(), "OnItemRemoved", Arguments(question.book));
			question.step = Step::kSent;
			question.time = 0.0f;
		}

		void Call()
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			Listen(question.script, true);
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> done(new Done(callDone, ++calls));
			if (vm->DispatchMethodCall(question.script, "OnItemRemoved", Arguments(question.book), done)) {
				question.step = Step::kCalled;
			} else {
				logs::info("Spell Tutor: its script can't be called, it gets an event instead");
				Send();
			}
		}
	}

	void Install()
	{
		const auto data = RE::TESDataHandler::GetSingleton();
		if (!data) {
			return;
		}
		// (by their names: the form ids change when somebody makes the plugin a light one)
		for (const auto form : data->GetFormArray<RE::TESQuest>()) {
			const std::string_view name = form && form->GetFormEditorID() ? form->GetFormEditorID() : "";
			if (name == "st_Quest") {
				quest = form;
			} else if (name == "st_MCMmenu") {
				menuQuest = form;
			}
		}
		if (!quest || !menuQuest) {
			quest = nullptr;
			return;
		}
		std::unordered_map<std::string_view, RE::TESGlobal**> wanted{ { "st_Learn", &globals.learn }, { "st_Unlearn", &globals.unlearn }, { "st_Disable", &globals.disable },
			{ "st_Visual", &globals.visual }, { "st_Time", &globals.time }, { "st_TimeBase", &globals.timeBase }, { "st_TimeLevel", &globals.timeLevel },
			{ "st_TimePerk", &globals.timePerk }, { "st_TimeSkill", &globals.timeSkill }, { "st_TimeMin", &globals.timeMin }, { "st_reqPerk", &globals.reqPerk },
			{ "st_reqSkill", &globals.reqSkill }, { "st_reqMagicka", &globals.reqMagicka }, { "st_Perk1", &globals.perk[0] }, { "st_Perk2", &globals.perk[1] },
			{ "st_Perk3", &globals.perk[2] }, { "st_Perk4", &globals.perk[3] }, { "st_Perk5", &globals.perk[4] }, { "st_Skill1", &globals.skill[0] },
			{ "st_Skill2", &globals.skill[1] }, { "st_Skill3", &globals.skill[2] }, { "st_Skill4", &globals.skill[3] }, { "st_Skill5", &globals.skill[4] } };
		for (const auto form : data->GetFormArray<RE::TESGlobal>()) {
			if (const auto name = form ? form->formEditorID.c_str() : nullptr) {
				if (const auto found = wanted.find(name); found != wanted.end()) {
					*found->second = form;
					wanted.erase(found);
				}
			}
		}
		if (!wanted.empty()) {
			logs::warn("Spell Tutor: {} of its settings aren't there ({}...): another version?", wanted.size(), wanted.begin()->first);
		}
		keepsTomes = GetModuleHandleW(L"DontEatSpellTomes.dll") != nullptr;
		LookAgain();
	}

	Status Now() { return status; }

	bool Ready()
	{
		if (!quest || question.step != Step::kNone || !Player()) {
			return false;
		}
		answer.reset();
		LookAgain();
		return Now() == Status::kWorking;
	}

	const char* Refuses(const RE::TESObjectBOOK* a_book, const RE::SpellItem* a_spell)
	{
		const auto player = Player();
		const auto script = Teacher();
		if (const auto forgotten = Property<RE::BGSListForm>(script, "st_UnlearnSpells"); Value(globals.unlearn) != 0.0f && forgotten && forgotten->HasForm(a_book)) {
			return "forgotten before, it is known again at once";
		}
		if (player->IsInCombat()) {
			return "in combat";
		}
		if (player->IsTrespassing()) {
			return "trespassing";
		}
		if (const auto banned = Property<RE::BGSListForm>(script, "st_BannedPlace"); banned && banned->HasForm(player->GetCurrentLocation())) {
			return "not in this place";
		}
		return TutorRules::Lacks(Ways(), StudentOf(a_spell));
	}

	Study StudyOf(const RE::TESObjectBOOK* a_book, const RE::SpellItem* a_spell)
	{
		Study study;
		if (Value(globals.visual) != 0.0f && Value(globals.time) != 0.0f) {
			study.hours = TutorRules::Hours(Ways(), StudentOf(a_spell));
		}
		if (ByProgress()) {
			study.known = TutorRules::Progress(a_book->GetName());
		}
		return study;
	}

	void Ask(RE::TESObjectBOOK* a_book, RE::SpellItem* a_spell, int a_before, bool a_shown)
	{
		answer.reset();
		question = {};
		question.script = Teacher();
		question.book = a_book;
		question.spell = a_spell;
		question.before = a_before;
		const auto player = Player();
		const auto box = Box();
		const auto begun = Begun(question.script);
		if (player->GetItemCount(a_book) >= a_before) {
			if (box) {
				player->RemoveItem(a_book, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, box);
				box->RemoveItem(a_book, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			} else {
				player->RemoveItem(a_book, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
		}
		if (!begun || !box) {
			GiveUp("its script is gone");
			return;
		}
		begun->SetBool(false);
		if (a_shown && globals.visual && globals.visual->value != 0.0f) {
			question.visual = globals.visual->value;
			globals.visual->value = 0.0f;
		}
		Call();
	}

	std::optional<Answer> Answered() { return std::exchange(answer, std::nullopt); }

	void Tick(float a_delta)
	{
		if (!quest) {
			return;
		}
		if (question.step == Step::kNone) {
			if ((lookIn -= a_delta) <= 0.0f) {
				lookIn = kLookEvery;
				LookAgain();
				if (Now() == Status::kWorking && std::exchange(loaded, false)) {
					Listen(Teacher(), false);  // (saved while it was being asked, it would still listen)
				}
			}
			return;
		}
		question.time += a_delta;
		const auto begun = Begun(question.script);
		const bool began = begun && begun->IsBool() && begun->GetBool();
		switch (question.step) {
		case Step::kCalled:
			if (callDone == calls) {
				if (began) {
					End();
				} else {
					logs::info("Spell Tutor: called, its script did nothing; it gets an event instead");
					Send();
				}
			} else if (!began && question.time > kHearsWithin) {
				GiveUp("its script wasn't run");
			} else if (question.time > kAnswersWithin) {
				GiveUp("its script doesn't come to an end");
			}
			break;
		case Step::kSent:
			if (began) {
				question.step = Step::kSettles;
				question.time = 0.0f;
			} else if (question.time > kHearsWithin) {
				GiveUp("its script didn't hear the event");
			}
			break;
		case Step::kSettles:
			if (question.time > kSettles) {
				End();
			}
			break;
		default:
			break;
		}
	}

	// (nothing of ours goes into the save)
	void BeforeSave() { VisualBack(); }

	void Reset()
	{
		VisualBack();
		question = {};
		answer.reset();
		failed = false;
		loaded = true;
		lookIn = 0.0f;
		if (quest && !keepsTomes) {
			status = Status::kStarting;
		}
	}
}
