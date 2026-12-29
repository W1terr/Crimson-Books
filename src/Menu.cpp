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
#include "Hints.h"
#include "Reader.h"
#include "Settings.h"

namespace Menu
{
	namespace
	{
		using namespace ImGuiMCP;

		constexpr auto  kSection = "Crimson Books";
		constexpr auto  kPage = "Settings";
		constexpr float kWidth = 240.0f;

		void Hint(const char* a_text)
		{
			SameLine();
			TextDisabled("(?)");
			if (IsItemHovered()) {
				SetTooltip("%s", a_text);
			}
		}

		void Heading(const char* a_text)
		{
			SeparatorText(a_text);
		}

		void Slider(const char* a_text, float& a_value, float a_min, float a_max, const char* a_format, const char* a_hint = nullptr)
		{
			SetNextItemWidth(kWidth);
			SliderFloat(a_text, &a_value, a_min, a_max, a_format);
			if (a_hint) {
				Hint(a_hint);
			}
		}

		// ---- the page (one setting per row)

		void __stdcall RenderSettings()
		{
			std::scoped_lock guard(Settings::Lock());
			auto&            s = Settings::Get();

			Checkbox("Enabled", &s.enabled);
			Hint("Books and notes are taken out and read in your hands while the world goes on, the game's own book menu never opens. Off: the game's own paused book menu. It also opens while you sneak, swim or ride.");
			BeginDisabled(!s.enabled);

			Heading("What is read in the hands");
			Checkbox("Books", &s.books);
			Checkbox("Notes, letters and treasure maps", &s.notes);
			Checkbox("From the inventory too", &s.fromInventory);
			Hint("Reading from the inventory closes it and the item is taken out in the world. Off: the inventory reads it the usual way.");
			BeginDisabled(!s.fromInventory);
			Checkbox("Back to the inventory afterwards", &s.backToInventory);
			EndDisabled();
			Checkbox("Hide everything else on the screen", &s.hideHud);
			Hint("The HUD and other mods' widgets are gone while you read, only the key hints of this mod stay. When a quest starts or moves on, they are back until it was shown.");
			Checkbox("Turn notes over for the next page", &s.flipNotes);
			Hint("The next page of a letter is on its other side: the hands turn it over.");

			Heading("While reading");
			Slider("Look around", s.lookAround, 0.0f, 1.5f, "%.2fx", "How far the camera goes with the mouse or the right stick. 0: it stays where it is.");
			Checkbox("Camera over the left shoulder", &s.leftShoulder);
			Hint("In 3rd person. The same as the sneak key while you read. It is remembered.");
			Checkbox("Show the keys on the screen", &s.showHints);
			Hint("With the key icons of the mod ImGui Icons, or of the interface mod that replaces them. Without it: plain keys.");
			BeginDisabled(!s.showHints);
			Slider("Height of the keys", s.hintHeight, 0.05f, 0.98f, "%.2f", "0.5 is the middle of the screen, 0.98 the bottom.");
			Slider("Size of the keys", s.hintSize, 0.5f, 2.0f, "%.2fx");
			EndDisabled();

			Heading("The hands");
			Checkbox("Hold letters in the left hand", &s.leftHand);
			Hint("The same as the change grip key while you read a letter. It is remembered.");
			Slider("Animation speed", s.animationSpeed, 0.3f, 3.0f, "%.2fx", "How fast the hands take things out, open them and put them away.");

			Heading("Attacked while reading");
			Checkbox("Drop it when hit", &s.dropWhenHit);
			Hint("A blow, an arrow or anything else that takes health makes the book or note fall to the ground (quest items stay in the inventory) and the hands are free to fight.");
			BeginDisabled(!s.dropWhenHit);
			Checkbox("Ready the hands", &s.readyWeapons);
			Hint("After the drop the weapons come out, or the fists if nothing is equipped.");
			EndDisabled();

			EndDisabled();

			Heading("Troubleshooting");
			if (Button("Read the animation files again")) {
				Reader::ReadAnimations();
			}
			Hint("After you changed them in Blender: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (the README there tells how).");
			if (const auto problem = AnimFiles::Problem(); !problem.empty()) {
				TextWrapped("%s", problem.c_str());
			}
			Checkbox("Detailed log", &s.debugLog);
			Hint("More lines in Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.");
			if (const auto problem = Pages::Problem(); !problem.empty()) {
				TextWrapped("%s", problem.c_str());
			}
			if (Button("Reset to defaults")) {
				s = Settings::Values{};
			}
		}

		// ---- the control hints on the screen (nothing but the finished strip is drawn here)

		void __stdcall RenderHints()
		{
			Hints::Seen();
			const float alpha = Hints::Alpha();
			const auto  strip = Pages::Hints();
			const auto  io = GetIO();
			const auto  list = alpha > 0.0f && strip.view && io ? GetForegroundDrawList() : nullptr;
			if (!list) {
				return;
			}
			const float x = std::round((io->DisplaySize.x - static_cast<float>(strip.width)) * 0.5f);
			const float y = std::round(io->DisplaySize.y * Settings::Copy().hintHeight - static_cast<float>(strip.height) * 0.5f);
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
		if (!SKSEMenuFramework::IsInstalled() || !GetMenuFrameworkModule()) {
			logs::info("SKSE Menu Framework is not installed: no menu (defaults are used, {} still works)", Settings::Path().filename().string());
			return;
		}
		SKSEMenuFramework::SetSection(kSection);
		SKSEMenuFramework::AddSectionItem(kPage, RenderSettings);
		SKSEMenuFramework::AddHudElement(RenderHints);
		SKSEMenuFramework::AddEvent(OnFrameworkEvent, 0.0f);
		logs::info("SKSE Menu Framework {} found, page added", SKSEMenuFramework::GetMenuFrameworkVersion());
	}
}
