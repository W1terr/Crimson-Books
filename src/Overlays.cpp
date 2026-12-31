#include "Overlays.h"

#include "Hook.h"

#include <Windows.h>

namespace Overlays
{
	namespace
	{
		std::atomic<bool> hidden{ false };

		// ---- what mods draw through SKSE Menu Framework

		using Draw = void(__stdcall*)();
		using Register = std::int64_t (*)(Draw);

		constexpr std::size_t kElements = 128;

		Register                                 registerElement = nullptr;
		std::array<std::atomic<Draw>, kElements> elements{};
		std::mutex                               elementsLock;

		template <std::size_t N>
		void __stdcall DrawElement()
		{
			if (const auto draw = elements[N].load(); draw && !hidden.load()) {
				draw();
			}
		}

		constexpr auto kDrawElement = []<std::size_t... N>(std::index_sequence<N...>) {
			return std::array<Draw, sizeof...(N)>{ &DrawElement<N>... };
		}(std::make_index_sequence<kElements>{});

		std::int64_t RegisterDetour(Draw a_draw)
		{
			const auto module = Hook::ModuleOf(reinterpret_cast<const void*>(a_draw));
			if (!module || module == Hook::ModuleOf(&hidden)) {
				return registerElement(a_draw);
			}
			const auto name = Hook::NameOf(module);
			if (TellsSomething(name)) {
				logs::info("{} draws on the screen: it stays while something is read", name);
				return registerElement(a_draw);
			}
			const std::scoped_lock lock(elementsLock);
			for (std::size_t i = 0; i < kElements; ++i) {
				const auto draw = elements[i].load();
				if (draw && draw != a_draw) {
					continue;
				}
				elements[i] = a_draw;
				logs::info("{} draws on the screen: it goes while something is read", name);
				return registerElement(kDrawElement[i]);
			}
			return registerElement(a_draw);
		}

		// ---- what mods draw on top of the HUD, from their hooks on its functions
		// They ask the game whether its menus are shown. While reading the answer is no for them, yes for the game's own part of it,
		// which draws the messages: so there is a hook on both sides of theirs.

		constexpr std::size_t kAdvanceMovie = 0x05;
		constexpr std::size_t kPostDisplay = 0x06;

		bool between = false;  // (main thread) in other mods' hooks
		bool shown = true;     // what the answer really is

		template <class F>
		void Outside(F&& a_func)
		{
			const auto ui = hidden.load() ? RE::UI::GetSingleton() : nullptr;
			if (!ui || between) {
				a_func();
				return;
			}
			shown = ui->IsShowingMenus();
			between = true;
			ui->ShowMenus(false);
			a_func();
			ui->ShowMenus(shown);
			between = false;
		}

		template <class F>
		void Inside(F&& a_func)
		{
			const auto ui = between ? RE::UI::GetSingleton() : nullptr;
			if (!ui) {
				a_func();
				return;
			}
			between = false;
			ui->ShowMenus(shown);
			a_func();
			ui->ShowMenus(false);
			between = true;
		}

		using Advance = void (*)(RE::IMenu*, float, std::uint32_t);
		using Display = void (*)(RE::IMenu*);

		Advance innerAdvance = nullptr;
		Advance outerAdvance = nullptr;
		Display innerDisplay = nullptr;
		Display outerDisplay = nullptr;

		void InnerAdvance(RE::IMenu* a_menu, float a_interval, std::uint32_t a_time)
		{
			Inside([&] { innerAdvance(a_menu, a_interval, a_time); });
		}
		void OuterAdvance(RE::IMenu* a_menu, float a_interval, std::uint32_t a_time)
		{
			Outside([&] { outerAdvance(a_menu, a_interval, a_time); });
		}
		void InnerDisplay(RE::IMenu* a_menu)
		{
			Inside([&] { innerDisplay(a_menu); });
		}
		void OuterDisplay(RE::IMenu* a_menu)
		{
			Outside([&] { outerDisplay(a_menu); });
		}

		// (the function that was there is known before anybody can come through)
		template <class F>
		void Replace(std::uintptr_t a_table, std::size_t a_index, F& a_original, F a_ours)
		{
			const auto slot = a_table + a_index * sizeof(void*);
			a_original = *reinterpret_cast<F*>(slot);
			REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(a_ours));
		}

		bool outside = false;

		// ---- menus without a movie: they draw in their own PostDisplay

		struct Layer
		{
			std::atomic<std::uintptr_t> table{ 0 };
			Display                     draw{ nullptr };
		};
		std::array<Layer, 16>                   layers;  // one for each class
		std::array<std::atomic<RE::IMenu*>, 16> gone{};
		std::mutex                              layersLock;

		void DisplayLayer(RE::IMenu* a_menu)
		{
			if (hidden.load() && std::ranges::any_of(gone, [&](const auto& a_gone) { return a_gone.load() == a_menu; })) {
				return;
			}
			const auto table = *reinterpret_cast<const std::uintptr_t*>(a_menu);
			for (const auto& layer : layers) {
				if (layer.table.load() == table) {
					layer.draw(a_menu);
					return;
				}
			}
		}
	}

	bool TellsSomething(std::string_view a_name)
	{
		std::string name(a_name);
		std::ranges::transform(name, name.begin(), [](char a_char) { return a_char >= 'A' && a_char <= 'Z' ? static_cast<char>(a_char + 32) : a_char; });
		return std::ranges::any_of(std::array{ "notif"sv, "messag"sv, "toast"sv, "popup"sv, "alert"sv, "subtitle"sv, "caption"sv, "tutorial"sv },
			[&](std::string_view a_word) { return name.contains(a_word); });
	}

	void Install()
	{
		const auto table = REL::Relocation<std::uintptr_t>{ RE::VTABLE_HUDMenu[0] }.address();
		Replace(table, kAdvanceMovie, innerAdvance, &InnerAdvance);
		Replace(table, kPostDisplay, innerDisplay, &InnerDisplay);
	}

	void WatchMenuFramework()
	{
		if (registerElement) {
			return;
		}
		const auto module = GetModuleHandleW(L"SKSEMenuFramework.dll");
		const auto function = module ? GetProcAddress(module, "RegisterHudElement") : nullptr;
		if (function) {
			Hook::AttachTo(reinterpret_cast<std::uintptr_t>(function), reinterpret_cast<void*>(&RegisterDetour), reinterpret_cast<void**>(&registerElement),
				"SKSE Menu Framework's screen elements");
		}
	}

	bool AddLayer(RE::IMenu& a_menu)
	{
		const auto table = *reinterpret_cast<const std::uintptr_t*>(&a_menu);
		const auto module = Hook::ModuleOf(reinterpret_cast<const void*>(table));
		if (!module || module == GetModuleHandleW(nullptr) || module == Hook::ModuleOf(&hidden)) {
			return false;  // (the game's own)
		}
		const std::scoped_lock lock(layersLock);
		const auto             layer = std::ranges::find_if(layers, [&](const auto& a_layer) { return a_layer.table == table || a_layer.table == 0; });
		const auto             place = std::ranges::find_if(gone, [&](const auto& a_gone) { return a_gone == &a_menu || a_gone == nullptr; });
		if (layer == layers.end() || place == gone.end()) {
			return false;
		}
		if (layer->table == 0) {
			layer->draw = *reinterpret_cast<Display*>(table + kPostDisplay * sizeof(void*));
			layer->table = table;
			REL::safe_write(table + kPostDisplay * sizeof(void*), reinterpret_cast<std::uintptr_t>(&DisplayLayer));
		}
		*place = &a_menu;
		return true;
	}

	void ForgetLayers()
	{
		for (auto& menu : gone) {
			menu = nullptr;
		}
	}

	void Set(bool a_hidden) { hidden = a_hidden; }

	void Tick()
	{
		// (only now has every mod put its hooks in place)
		if (hidden.load() && !outside) {
			outside = true;
			const auto table = REL::Relocation<std::uintptr_t>{ RE::VTABLE_HUDMenu[0] }.address();
			Replace(table, kAdvanceMovie, outerAdvance, &OuterAdvance);
			Replace(table, kPostDisplay, outerDisplay, &OuterDisplay);
		}
	}
}
