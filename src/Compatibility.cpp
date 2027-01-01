#include "Compatibility.h"

#include "ConvenientReading.h"
#include "EasyText.h"
#include "HudMode.h"
#include "ImprovedCamera.h"
#include "OtherTexts.h"
#include "ScholarsHabit.h"
#include "Settings.h"
#include "SmoothCam.h"
#include "SpellLearning.h"
#include "SpellTutor.h"

#include <Windows.h>

namespace Compatibility
{
	namespace
	{
		struct Found
		{
			bool animated{ false };
			bool icons{ false };
		};
		Found found;

		constexpr auto kLoadGame = "Load a game to see if it works.";
		constexpr auto kTomesOff = "Spell tomes are switched off on the Settings page.";

		bool Loaded(const wchar_t* a_dll) { return GetModuleHandleW(a_dll) != nullptr; }

		bool HasFile(const char* a_path)
		{
			RE::BSResourceNiBinaryStream file(a_path);
			return file.good();
		}

		State Works(bool a_there, bool a_works) { return !a_there ? State::kMissing : a_works ? State::kWorking : State::kProblem; }

		bool TomesInHands(const Settings::Values& a_settings) { return a_settings.enabled && a_settings.fromInventory && a_settings.tomes; }

		Mod Tutor()
		{
			Mod mod{ "Spell Tutor", State::kMissing, "Spell tomes are studied in your hands: pages turn while the time passes, then the book shows if the spell was learned. Spell Tutor's rules and settings decide.", nullptr, Switches::kSpellTutor };
			switch (SpellTutor::Now()) {
			case SpellTutor::Status::kMissing:
				break;
			case SpellTutor::Status::kStarting:
				mod.state = State::kWaiting;
				mod.note = kLoadGame;
				break;
			case SpellTutor::Status::kOff:
				mod.state = State::kOff;
				mod.note = "Spell Tutor is disabled in its own menu.";
				break;
			case SpellTutor::Status::kBlocked:
				mod.state = State::kProblem;
				mod.note = "Don't Eat Spell Tomes (a part of Immersive Spell Learning - DESTified) stops Spell Tutor from working. Use only one of them.";
				break;
			case SpellTutor::Status::kFailed:
				mod.state = State::kProblem;
				mod.note = "Its script did not answer. Spell Tutor reads the tomes its own way until you load a game.";
				break;
			case SpellTutor::Status::kWorking:
				mod.state = State::kWorking;
				break;
			}
			if (const auto& settings = Settings::Get(); mod.state == State::kWorking && (!settings.spellTutor || !TomesInHands(settings))) {
				mod.state = State::kOff;
				mod.note = !settings.spellTutor ? "Switched off here. Spell Tutor reads the tomes its own way." : kTomesOff;
			}
			return mod;
		}

		Mod Learning()
		{
			const auto  status = SpellLearning::Now();
			const auto& settings = Settings::Get();
			if (status == SpellLearning::Status::kOther) {
				Mod mod{ "Don't Eat Spell Tomes", State::kMissing, "The tome opens in your hands and stays in your inventory." };
				mod.state = TomesInHands(settings) ? State::kWorking : State::kOff;
				return mod;
			}
			Mod mod{ "Immersive Spell Learning - DESTified", State::kMissing, "Its questions come up over the open tome, and pages turn while you study. Once the spell is fully learned, the tome is used up.", nullptr, Switches::kSpellLearning };
			switch (status) {
			case SpellLearning::Status::kStarting:
				mod.state = State::kWaiting;
				mod.note = kLoadGame;
				break;
			case SpellLearning::Status::kFailed:
				mod.state = State::kProblem;
				mod.note = "Its script did not answer. It works its own way until you load a game.";
				break;
			case SpellLearning::Status::kWorking:
				mod.state = State::kWorking;
				if (!settings.spellLearning) {
					mod.state = State::kOff;
					mod.note = "Switched off here. It works its own way.";
				} else if (!TomesInHands(settings)) {
					mod.state = State::kOff;
					mod.note = kTomesOff;
				}
				break;
			default:
				break;
			}
			return mod;
		}

		Mod Habit()
		{
			Mod         mod{ "A Scholar's Habit", State::kMissing, "A book read on a seat gives its bonus, and its thought cloud is shown while you read.", nullptr, Switches::kScholarsHabit };
			const auto& settings = Settings::Get();
			switch (ScholarsHabit::Now()) {
			case ScholarsHabit::Status::kMissing:
				return mod;
			case ScholarsHabit::Status::kStarting:
				mod.state = State::kWaiting;
				mod.note = kLoadGame;
				break;
			case ScholarsHabit::Status::kFailed:
				mod.state = State::kProblem;
				mod.note = "Its script did not answer.";
				break;
			case ScholarsHabit::Status::kWorking:
				mod.state = State::kWorking;
				break;
			}
			if (!settings.scholarsHabit) {
				mod.state = State::kOff;
				mod.note = "Switched off here. Books in your hands give no bonus.";
			}
			return mod;
		}

		Mod PlainReading()
		{
			Mod mod{ "Convenient Reading UI", State::kMissing, "The text on the pages has its font size and ink color.", nullptr, Switches::kConvenientReading };
			if (ConvenientReading::There()) {
				mod.state = State::kWorking;
				if (!Settings::Get().convenientReading) {
					mod.state = State::kOff;
					mod.note = "Switched off here. The text has the game's own size and color.";
				}
			}
			return mod;
		}

		Mod EasyReading()
		{
			Mod mod{ "Easy2Read", State::kMissing, "Its key shows the text in a plain font over the book in your hands." };
			mod.state = Works(EasyText::There(), EasyText::Works());
			if (mod.state == State::kProblem) {
				mod.note = "Version 2.0 or later is needed.";
			}
			return mod;
		}
	}

	void Install()
	{
		ConvenientReading::Read();
		found.animated = Loaded(L"AnimatedInteractions.dll");
		found.icons = HasFile("Interface\\ImGuiIcons\\Icons\\Wheel.png") || HasFile("Interface\\ImGuiIcons\\Icons\\F.png");

		std::string there;
		for (const auto& mod : Mods()) {
			if (mod.state != State::kMissing) {
				constexpr const char* kStates[]{ "", "working", "known once a game is loaded", "off", "a problem" };
				there += std::format("{}{} ({})", there.empty() ? "" : ", ", mod.name, kStates[static_cast<std::size_t>(mod.state)]);
			}
		}
		logs::info("Mods there is a patch for: {}", there.empty() ? "none" : there);
	}

	std::vector<Mod> Mods()
	{
		return {
			Tutor(),
			Learning(),
			Habit(),
			PlainReading(),
			EasyReading(),
			{ "ImGui Icons", found.icons ? State::kWorking : State::kMissing, "The keys on the screen have its icons." },
			{ "Animated Interactions", found.animated ? State::kWorking : State::kMissing, "Its copy of the book in your hand is hidden while you read." },
			{ "Alchemist's Journal", Works(OtherTexts::There(), OtherTexts::Works()), "The journal's pages are shown in your hands." },
			{ "SmoothCam", Works(SmoothCam::There(), SmoothCam::Works()), "It hands over the camera while you read." },
			{ "Improved Camera", ImprovedCamera::Loaded() ? State::kWorking : State::kMissing, "The body stays out of view when you go back to 1st person." },
			{ "Better Third Person Selection", Works(HudMode::SelectionThere(), HudMode::SelectionWorks()), "Its selection is hidden while you read." },
		};
	}
}
