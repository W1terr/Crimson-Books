#include "HudMode.h"

#include <Windows.h>

namespace HudMode
{
	namespace
	{
		// (vanilla and the HUD replacers alike: the message lines, quest updates, hint texts and subtitles are shown in it. The
		// Book Menu's own mode would hide the last two.)
		constexpr auto kMode = "MovementDisabled";
		constexpr auto kShowElements = "_root.HUDMovieBaseInstance.ShowElements";

		std::atomic<bool> reading{ false };
		std::atomic<bool> refresh{ false };  // the crosshair is told to the HUD again

		template <class F>
		void OnUIThread(F&& a_func)
		{
			SKSE::GetTaskInterface()->AddUITask([func = std::forward<F>(a_func)]() {
				const auto ui = RE::UI::GetSingleton();
				const auto menu = ui ? ui->GetMenu(RE::HUDMenu::MENU_NAME) : nullptr;
				if (menu && menu->uiMovie) {
					func(*menu->uiMovie);
				}
			});
		}

		bool Show(RE::GFxMovieView& a_movie, bool a_on)
		{
			std::array<RE::GFxValue, 2> args;
			args[0].SetString(kMode);
			args[1].SetBoolean(a_on);
			return a_movie.Invoke(kShowElements, nullptr, args.data(), static_cast<std::uint32_t>(args.size()));
		}

		// Better Third Person Selection draws the crosshair's text by itself: its own interface (V0) hides that
		class SelectionAPI
		{
		public:
			virtual bool GetSelectionEnabled() noexcept = 0;
			virtual bool GetWidget3DEnabled() noexcept = 0;
			virtual void HideSelectionWidget(std::string a_source) noexcept = 0;
			virtual void ShowSelectionWidget(std::string a_source) noexcept = 0;
		};
		constexpr auto kSource = "CrimsonBooks";  // (short: no heap string goes to the other DLL)

		SelectionAPI* Selection()
		{
			static SelectionAPI* const api = [] {
				using Request = void* (*)(int);
				const auto module = GetModuleHandleW(L"BetterThirdPersonSelection.dll");
				const auto request = module ? reinterpret_cast<Request>(GetProcAddress(module, "RequestPluginAPI")) : nullptr;
				return request ? static_cast<SelectionAPI*>(request(0)) : nullptr;
			}();
			return api;
		}

		// Some HUDs show what is under the crosshair in every mode: while reading they are told that there is nothing.
		struct ProcessMessage
		{
			static RE::UI_MESSAGE_RESULTS thunk(RE::HUDMenu* a_menu, RE::UIMessage& a_message)
			{
				if (reading.load() && a_message.type == RE::UI_MESSAGE_TYPE::kUpdate && a_message.data) {
					if (const auto data = skyrim_cast<RE::HUDData*>(a_message.data)) {
						switch (data->type.get()) {
						case RE::HUD_MESSAGE_TYPE::kSetCrosshairTarget:
						case RE::HUD_MESSAGE_TYPE::kSetCrosshairTargetTextOnly:
							data->type = RE::HUD_MESSAGE_TYPE::kSetCrosshairTarget;
							data->crosshairRef = {};
							data->text = "";
							break;
						case RE::HUD_MESSAGE_TYPE::kSetLoadDoorInfo:
							data->show = false;
							break;
						default:
							break;
						}
					}
				}
				return func(a_menu, a_message);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> table{ RE::VTABLE_HUDMenu[0] };
		ProcessMessage::func = table.write_vfunc(0x04, ProcessMessage::thunk);
	}

	void Set(bool a_reading)
	{
		if (reading.exchange(a_reading) == a_reading) {
			return;
		}
		OnUIThread([a_reading](RE::GFxMovieView& a_movie) {
			if (!Show(a_movie, a_reading)) {
				logs::warn("The HUD has no ShowElements: it stays as it is while you read");
			}
		});
		if (const auto api = Selection()) {
			if (a_reading) {
				api->HideSelectionWidget(kSource);
			} else {
				api->ShowSelectionWidget(kSource);
			}
		}
		refresh = true;
	}

	void Tick()
	{
		if (refresh.exchange(false)) {
			// (the HUD hears of the crosshair only when that changes)
			if (const auto player = RE::PlayerCharacter::GetSingleton()) {
				player->UpdateCrosshairs();
			}
		}
		if (!reading.load()) {
			return;
		}
		// a menu or a mod may have put another mode on top of ours
		OnUIThread([](RE::GFxMovieView& a_movie) {
			if (!reading.load()) {
				return;  // (over since this was asked)
			}
			RE::GFxValue modes;
			RE::GFxValue top;
			if (!a_movie.GetVariable(&modes, "_root.HUDMovieBaseInstance.HUDModes") || !modes.IsArray()) {
				return;
			}
			const auto count = modes.GetArraySize();
			if (count > 0 && modes.GetElement(count - 1, &top) && top.IsString() && std::string_view{ top.GetString() } == kMode) {
				return;
			}
			Show(a_movie, true);
		});
	}
}
