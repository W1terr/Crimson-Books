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
		std::atomic<bool> quiet{ false };    // reading, and what goes has faded away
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

		// What the mode hides fades first. Each part keeps its own alpha in itself (kWhole): other mods set these too, and the one
		// that isn't what was last written (kLast) is the new one of theirs.
		constexpr auto kWhole = "crimsonBooksWhole";
		constexpr auto kLast = "crimsonBooksLast";

		std::optional<double> Number(const RE::GFxValue& a_of, const char* a_name)
		{
			RE::GFxValue value;
			return a_of.GetMember(a_name, &value) && value.IsNumber() ? std::optional(value.GetNumber()) : std::nullopt;
		}

		void FadeParts(RE::GFxMovieView& a_movie, double a_shown)
		{
			RE::GFxValue parts;
			if (!a_movie.GetVariable(&parts, "_root.HUDMovieBaseInstance.HudElements") || !parts.IsArray()) {
				return;
			}
			for (std::uint32_t i = 0; i < parts.GetArraySize(); ++i) {
				RE::GFxValue part;
				if (!parts.GetElement(i, &part) || !part.IsDisplayObject() || part.HasMember(kMode)) {
					continue;
				}
				const auto alpha = Number(part, "_alpha");
				const auto last = Number(part, kLast);
				if (!alpha || (!last && a_shown >= 1.0)) {
					continue;
				}
				const bool   ours = last && std::abs(*alpha - *last) <= 1.0;
				const double whole = ours ? Number(part, kWhole).value_or(100.0) : *alpha;
				if (a_shown >= 1.0) {
					part.SetMember("_alpha", whole);
					part.DeleteMember(kWhole);
					part.DeleteMember(kLast);
				} else {
					part.SetMember("_alpha", whole * a_shown);
					part.SetMember(kWhole, whole);
					part.SetMember(kLast, whole * a_shown);
				}
			}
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

		constexpr auto kSelection = L"BetterThirdPersonSelection.dll";

		SelectionAPI* Selection()
		{
			static SelectionAPI* const api = [] {
				using Request = void* (*)(int);
				const auto module = GetModuleHandleW(kSelection);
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
				if (quiet.load() && a_message.type == RE::UI_MESSAGE_TYPE::kUpdate && a_message.data) {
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

	bool SelectionThere() { return GetModuleHandleW(kSelection) != nullptr; }

	// (only asked when something is read: it may not be ready before)
	bool SelectionWorks() { return SelectionThere() && GetProcAddress(GetModuleHandleW(kSelection), "RequestPluginAPI"); }

	void Install()
	{
		REL::Relocation<std::uintptr_t> table{ RE::VTABLE_HUDMenu[0] };
		ProcessMessage::func = table.write_vfunc(0x04, ProcessMessage::thunk);
	}

	void Set(bool a_reading, float a_shown)
	{
		const bool gone = a_reading && a_shown <= 0.0f;
		if (quiet.exchange(gone) != gone) {
			refresh = true;
		}
		OnUIThread([gone, a_shown](RE::GFxMovieView& a_movie) {
			static bool in = false;  // the mode
			if (gone != in) {
				in = gone;
				if (!Show(a_movie, gone)) {
					logs::warn("The HUD has no ShowElements: it stays as it is while you read");
				}
			}
			// (hidden by the mode now: the alphas can be the mods' own again)
			FadeParts(a_movie, gone ? 1.0 : static_cast<double>(a_shown));
		});
		if (reading.exchange(a_reading) == a_reading) {
			return;
		}
		if (const auto api = Selection()) {
			if (a_reading) {
				api->HideSelectionWidget(kSource);
			} else {
				api->ShowSelectionWidget(kSource);
			}
		}
	}

	void Tick()
	{
		if (refresh.exchange(false)) {
			// (the HUD hears of the crosshair only when that changes)
			if (const auto player = RE::PlayerCharacter::GetSingleton()) {
				player->UpdateCrosshairs();
			}
		}
		if (!quiet.load()) {
			return;
		}
		// a menu or a mod may have put another mode on top of ours
		OnUIThread([](RE::GFxMovieView& a_movie) {
			if (!quiet.load()) {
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
