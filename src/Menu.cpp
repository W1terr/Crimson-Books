// SKSE Menu Framework 3 API (https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API, LGPL-2.1).
// It pulls in windows.h, so only this file includes it.
#define _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
#pragma warning(push, 0)
#include "SKSEMenuFramework.h"
#pragma warning(pop)
#undef GetObject
#undef PlaySound

#include "Menu.h"

#include "AnimFiles.h"
#include "Compatibility.h"
#include "EasyText.h"
#include "Hints.h"
#include "Keys.h"
#include "Lang.h"
#include "Reader.h"
#include "Settings.h"

namespace Menu
{
	namespace
	{
		using namespace ImGuiMCP;
		using Lang::T;

		constexpr auto  kSection = "Crimson Books";
		constexpr auto  kPage = "Settings";
		constexpr auto  kModsPage = "Compatibility";
		constexpr float kWidth = 240.0f;

		// the pages' names in the sidebar now (they follow the language)
		std::string pageShown;
		std::string modsPageShown;

		// translated label with a fixed ImGui id (it must not change with the language)
		std::string Id(const char* a_english)
		{
			return std::format("{}###{}", T(a_english), a_english);
		}

		void Hint(const char* a_text)
		{
			SameLine();
			TextDisabled("(?)");
			if (IsItemHovered()) {
				SetTooltip("%s", T(a_text));
			}
		}

		void Heading(const char* a_text)
		{
			SeparatorText(T(a_text));
		}

		void Slider(const char* a_text, float& a_value, float a_min, float a_max, const char* a_format, const char* a_hint = nullptr)
		{
			SetNextItemWidth(kWidth);
			SliderFloat(Id(a_text).c_str(), &a_value, a_min, a_max, a_format);
			if (a_hint) {
				Hint(a_hint);
			}
		}

		// ---- the language

		void RenamePages()
		{
			// SKSE Menu Framework 3.8 renames sidebar entries (not in the API header)
			using RenameSection = bool (*)(const char* a_path, const char* a_newName);
			static const auto rename = SKSEMenuFramework::Model::Internal::GetFunction<RenameSection>("RenameSection");
			const auto give = [](std::string& a_shown, const std::string& a_wanted) {
				if (rename && a_wanted != a_shown && rename(std::format("{}/{}", kSection, a_shown).c_str(), a_wanted.c_str())) {
					a_shown = a_wanted;
				}
			};
			give(pageShown, T(kPage));
			give(modsPageShown, T(kModsPage));
		}

		void LanguagePicker(Settings::Values& a_s)
		{
			const auto before = a_s.language;
			SetNextItemWidth(kWidth);
			if (BeginCombo(Id("Language").c_str(), a_s.language == "auto" ? T("Same as the game") : Lang::Current().name)) {
				if (Selectable(Id("Same as the game").c_str(), a_s.language == "auto")) {
					a_s.language = "auto";
				}
				for (const auto& language : Lang::All()) {
					if (Selectable(language.name, a_s.language == language.id)) {
						a_s.language = language.id;
					}
				}
				EndCombo();
			}
			if (a_s.language != before) {
				Lang::Set(a_s.language);
				RenamePages();
			}
			// without the right glyphs the framework draws "?" for every letter, so this is also shown in English
			if (const auto glyphs = Lang::Current().glyphs) {
				constexpr auto kGlyphHint = "If you see ? instead of letters: in SKSE Menu Framework open Options > Open Settings and set Character Glyphs to {}.";
				const auto     filled = [&](std::string a_text) {
                    const auto at = a_text.find("{}");
                    return at != std::string::npos ? a_text.replace(at, 2, glyphs) : a_text;
				};
				TextWrapped("%s", filled(T(kGlyphHint)).c_str());
				TextDisabled("%s", filled(kGlyphHint).c_str());
			}
		}

		// ---- whose buttons the hints show for a gamepad

		void PadPicker(Settings::Values& a_s)
		{
			const std::array names{ T("Automatic"), "Xbox", "PlayStation" };
			static_assert(static_cast<int>(Keys::Pad::kXbox) == 1 && static_cast<int>(Keys::Pad::kPlayStation) == 2);
			SetNextItemWidth(kWidth);
			if (BeginCombo(Id("Gamepad buttons").c_str(), names[static_cast<std::size_t>(std::clamp(a_s.padButtons, 0, 2))])) {
				for (int i = 0; i < static_cast<int>(names.size()); ++i) {
					if (Selectable(std::format("{}###Pad{}", names[static_cast<std::size_t>(i)], i).c_str(), a_s.padButtons == i)) {
						a_s.padButtons = i;
					}
				}
				EndCombo();
			}
			Hint("Which buttons the keys on the screen show. The game takes a PlayStation gamepad connected through Steam for an Xbox one: choose PlayStation then.");
		}

		// ---- the page (one setting per row)

		void __stdcall RenderSettings()
		{
			std::scoped_lock guard(Settings::Lock());
			auto&            s = Settings::Get();

			LanguagePicker(s);
			Spacing();
			Checkbox(Id("Enabled").c_str(), &s.enabled);
			Hint("Books and notes are taken out and read in your hands while the world goes on, the game's own book menu never opens. Off: the game's own paused book menu. It also opens while you sneak, swim or ride.");
			BeginDisabled(!s.enabled);

			Heading("What is read in the hands");
			Checkbox(Id("Books").c_str(), &s.books);
			Checkbox(Id("Notes, letters and treasure maps").c_str(), &s.notes);
			Checkbox(Id("From the inventory too").c_str(), &s.fromInventory);
			Hint("Reading from the inventory closes it and the item is taken out in the world. Off: the inventory reads it the usual way.");
			BeginDisabled(!s.fromInventory);
			Checkbox(Id("Spell tomes").c_str(), &s.tomes);
			Hint("An unknown spell tome is taken out and opened, light in the color of its school of magic comes out of it, then it floats and falls apart into sparks, and the spell is learned. Put it away before it floats to keep it. Off: the tome is gone at once, as in the game.");
			BeginDisabled(!s.tomes);
			Checkbox(Id("Back to the inventory after a spell tome").c_str(), &s.tomeToInventory);
			Hint("The inventory opens again once the spell is learned. Off: you go on in the world.");
			EndDisabled();
			Checkbox(Id("Back to the inventory afterwards").c_str(), &s.backToInventory);
			EndDisabled();
			Checkbox(Id("Hide the HUD while reading").c_str(), &s.hideHud);
			Hint("The compass, the bars, the crosshair and other mods' widgets are gone while you read. Messages, quest updates, hints and subtitles are still shown.");
			Checkbox(Id("Turn notes over for the next page").c_str(), &s.flipNotes);
			Hint("The next page of a letter is on its other side: the hands turn it over.");
			Checkbox(Id("Light the page with a light spell").c_str(), &s.lightSpell);
			Hint("If you know Candlelight, Magelight or another light spell, a key (the shout key) lights what you read: your hand passes over the page and a small light stays there. The same key puts it out. It costs no magicka.");
			BeginDisabled(!s.lightSpell);
			Slider("Brightness of the light", s.lightPower, 0.2f, 2.0f, "%.2fx");
			EndDisabled();

			Heading("While reading");
			Checkbox(Id("Always read in 1st person").c_str(), &s.firstPerson);
			Hint("Started in 3rd person, the camera goes to your eyes while you read and back over the shoulder afterwards. The view key still changes it.");
			Slider("Look around", s.lookAround, 0.0f, 1.5f, "%.2fx", "How far the camera goes with the mouse or the right stick. 0: it stays where it is.");
			Checkbox(Id("Camera over the left shoulder").c_str(), &s.leftShoulder);
			Hint("In 3rd person. The same as the sneak key while you read. It is remembered.");
			Checkbox(Id("Change the camera height").c_str(), &s.adjustCamera);
			Hint("If the camera is too high or too low for you. 0 is the normal height. The camera still looks at what you read. In 1st person it moves only a little.");
			BeginDisabled(!s.adjustCamera);
			Slider("Camera height: books", s.cameraBooks, -60.0f, 60.0f, "%.0f");
			Slider("Camera height: notes, letters and maps", s.cameraNotes, -60.0f, 60.0f, "%.0f");
			Slider("Camera height: spell tomes", s.cameraTomes, -60.0f, 60.0f, "%.0f");
			EndDisabled();
			Checkbox(Id("Show the keys on the screen").c_str(), &s.showHints);
			Hint("With the key icons of the mod ImGui Icons, or of the interface mod that replaces them. Without it: plain keys.");
			BeginDisabled(!s.showHints);
			PadPicker(s);
			Slider("Height of the keys", s.hintHeight, 0.05f, 0.98f, "%.2f", "0.5 is the middle of the screen, 0.98 the bottom.");
			Slider("Size of the keys", s.hintSize, 0.5f, 2.0f, "%.2fx");
			EndDisabled();

			Heading("The hands");
			Checkbox(Id("Hold letters in the left hand").c_str(), &s.leftHand);
			Hint("The same as the change grip key while you read a letter. It is remembered.");
			Checkbox(Id("Put it back where it lay").c_str(), &s.putBack);
			Hint("A book or note you read where it lies goes back to the same place when you are done. Off: the hands let it fall. When you are hit, it falls either way.");
			Slider("Animation speed", s.animationSpeed, 0.3f, 3.0f, "%.2fx", "How fast the hands take things out, open them and put them away.");

			Heading("Attacked while reading");
			Checkbox(Id("Drop it when hit").c_str(), &s.dropWhenHit);
			Hint("A blow, an arrow or anything else that takes health makes the book or note fall to the ground (quest items stay in the inventory) and the hands are free to fight.");
			BeginDisabled(!s.dropWhenHit);
			Checkbox(Id("Ready the hands").c_str(), &s.readyWeapons);
			Hint("After the drop the weapons come out, or the fists if nothing is equipped.");
			EndDisabled();

			EndDisabled();

			Heading("Troubleshooting");
			if (Button(Id("Read the animation files again").c_str())) {
				Reader::ReadAnimations();
			}
			Hint("After you changed them in Blender: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (the README there tells how).");
			if (const auto problem = AnimFiles::Problem(); !problem.empty()) {
				TextWrapped("%s", problem.c_str());
			}
			Checkbox(Id("Detailed log").c_str(), &s.debugLog);
			Hint("More lines in Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.");
			if (const auto problem = Pages::Problem(); !problem.empty()) {
				TextWrapped("%s", T(problem.c_str()));
			}
			if (Button(Id("Reset to defaults").c_str())) {
				const auto language = s.language;
				s = Settings::Values{};
				s.language = language;  // the language stays
			}
		}

		// ---- the other mods' page

		void StateText(Compatibility::State a_state)
		{
			using State = Compatibility::State;
			const auto show = [](ImU32 a_color, const char* a_text) {
				PushStyleColor(ImGuiCol_Text, a_color);
				TextUnformatted(a_text);
				PopStyleColor();
			};
			// (colors: alpha, blue, green, red)
			switch (a_state) {
			case State::kWorking:
				show(0xFF6CCB5Fu, T("Working"));
				break;
			case State::kWaiting:
				show(0xFFD0D0D0u, T("Waiting"));
				break;
			case State::kOff:
				show(0xFFA0A0A0u, T("Off"));
				break;
			case State::kProblem:
				show(0xFF5A5AF0u, T("Not working"));
				break;
			default:
				show(0xFF808080u, T("Not installed"));
				break;
			}
		}

		void __stdcall RenderMods()
		{
			std::scoped_lock guard(Settings::Lock());
			auto&            s = Settings::Get();
			const auto       mods = Compatibility::Mods();

			TextWrapped("%s", T("Mods with a patch built into Crimson Books. The patches switch on by themselves."));

			Heading("Installed");
			bool any = false;
			for (const auto& mod : mods) {
				if (mod.state == Compatibility::State::kMissing) {
					continue;
				}
				any = true;
				Spacing();
				TextUnformatted(mod.name);
				SameLine();
				StateText(mod.state);
				TextWrapped("%s", T(mod.what));
				if (mod.note) {
					TextWrapped("%s", T(mod.note));
				}
				switch (mod.switches) {
				case Compatibility::Switches::kSpellTutor:
					Checkbox(Id("Study spell tomes in your hands").c_str(), &s.spellTutor);
					Hint("Off: Spell Tutor reads the tomes its own way, with its black screen.");
					break;
				case Compatibility::Switches::kSpellLearning:
					Checkbox(Id("Study its spell tomes in your hands").c_str(), &s.spellLearning);
					Hint("Off: its own animation and black screen are used, and the tomes stay in your inventory.");
					break;
				case Compatibility::Switches::kScholarsHabit:
					Checkbox(Id("Count the books in your hands").c_str(), &s.scholarsHabit);
					Hint("Its own rules decide: sit down, read long enough, and each book gives its bonus only as often as you chose in its installer.");
					BeginDisabled(!s.scholarsHabit);
					Checkbox(Id("Golden shimmer on the page").c_str(), &s.scholarsGlint);
					EndDisabled();
					Hint("The page shines once, with a quiet sound, when the book gives its bonus.");
					break;
				case Compatibility::Switches::kConvenientReading:
					Checkbox(Id("Use its font size and ink color").c_str(), &s.convenientReading);
					Hint("The sizes are in Convenient Reading.ini. A change shows the next time you open a book.");
					break;
				default:
					break;
				}
			}
			if (!any) {
				TextDisabled("%s", T("None of them."));
			}

			if (std::ranges::any_of(mods, [](const auto& a_mod) { return a_mod.state == Compatibility::State::kMissing; })) {
				Heading("Not installed");
				for (const auto& mod : mods) {
					if (mod.state == Compatibility::State::kMissing) {
						TextDisabled("%s", mod.name);
					}
				}
			}
		}

		// ---- the control hints on the screen (nothing but the finished strip is drawn here)

		void __stdcall RenderHints()
		{
			EasyText::DrawElsewhere();
			const float alpha = Hints::Alpha();
			const auto  strip = Pages::Hints();
			const auto  io = GetIO();
			const auto  list = alpha > 0.0f && strip.view && io ? GetForegroundDrawList() : nullptr;
			if (!list) {
				return;
			}
			const float x = std::round((io->DisplaySize.x - static_cast<float>(strip.width)) * 0.5f);
			const float y = std::round(io->DisplaySize.y * Settings::One(&Settings::Values::hintHeight) - static_cast<float>(strip.height) * 0.5f);
			const auto  color = 0x00FFFFFFu | static_cast<ImU32>(alpha * 235.0f) << 24;
			ImDrawListManager::AddImage(list, reinterpret_cast<ImTextureID>(strip.view), ImVec2(x, y),
				ImVec2(x + static_cast<float>(strip.width), y + static_cast<float>(strip.height)), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), color);
		}

		void __stdcall OnFrameworkEvent(SKSEMenuFramework::Model::EventType a_type)
		{
			if (a_type == SKSEMenuFramework::Model::EventType::kCloseMenu) {
				Settings::Save();  // it locks the settings itself
			}
		}
	}

	void Register()
	{
		Lang::Set(Settings::One(&Settings::Values::language));  // the key hints need it too
		if (!SKSEMenuFramework::IsInstalled() || !GetMenuFrameworkModule()) {
			logs::info("SKSE Menu Framework is not installed: no menu (defaults are used, {} still works)", Settings::Path().filename().string());
			return;
		}
		SKSEMenuFramework::SetSection(kSection);
		pageShown = T(kPage);
		SKSEMenuFramework::AddSectionItem(pageShown.c_str(), RenderSettings);
		modsPageShown = T(kModsPage);
		SKSEMenuFramework::AddSectionItem(modsPageShown.c_str(), RenderMods);
		SKSEMenuFramework::AddHudElement(RenderHints);
		SKSEMenuFramework::AddEvent(OnFrameworkEvent, 0.0f);
		logs::info("SKSE Menu Framework {} found, pages added", SKSEMenuFramework::GetMenuFrameworkVersion());
	}
}
