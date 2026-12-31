#include "Overlays.h"

#include "Hook.h"
#include "ScreenMix.h"

#include <Windows.h>

namespace Overlays
{
	namespace
	{
		std::atomic<float> shown{ 1.0f };

		bool Gone() { return shown.load() <= 0.0f; }

		// ---- what mods draw through SKSE Menu Framework

		using Draw = void(__stdcall*)();
		using Register = std::int64_t (*)(Draw);

		constexpr std::size_t kElements = 128;

		Register                                 registerElement = nullptr;
		std::array<std::atomic<Draw>, kElements> elements{};
		std::mutex                               elementsLock;

		// Half see-through: what an element has put into ImGui's lists gets that much of its alpha. (The start of ImDrawList: three
		// vectors, the third one has the corners.)
		struct Corner
		{
			std::array<float, 4> place;
			std::uint32_t        color;
		};
		struct DrawList
		{
			std::array<std::byte, 32> others;
			int                       count;
			int                       room;
			Corner*                   corners;
		};
		static_assert(sizeof(Corner) == 20 && offsetof(DrawList, corners) == 40);

		using List = DrawList* (*)();
		using End = void (*)();

		List  screenLists[2]{};  // behind and in front of all windows
		List  windowList = nullptr;
		End   endWindow = nullptr;
		End   endChild = nullptr;
		float elementShown = 1.0f;  // the element that draws now, and what of its windows is done
		std::vector<std::pair<DrawList*, int>> windowsDone;

		void FadeFrom(DrawList& a_list, int a_first)
		{
			for (int i = std::max(a_first, 0); i < a_list.count; ++i) {
				auto&      color = a_list.corners[i].color;
				const auto alpha = static_cast<std::uint32_t>(static_cast<float>(color >> 24) * elementShown + 0.5f);
				color = (color & 0x00FFFFFFu) | alpha << 24;
			}
		}

		void FadeWindow()
		{
			const auto list = elementShown < 1.0f && windowList ? windowList() : nullptr;
			if (!list) {
				return;
			}
			auto done = std::ranges::find(windowsDone, list, &std::pair<DrawList*, int>::first);
			if (done == windowsDone.end()) {
				done = windowsDone.insert(done, { list, 0 });
			}
			FadeFrom(*list, done->second);
			done->second = list->count;
		}

		void EndWindow()
		{
			FadeWindow();
			endWindow();
		}
		void EndChild()
		{
			FadeWindow();
			endChild();
		}

		template <std::size_t N>
		void __stdcall DrawElement()
		{
			const auto  draw = elements[N].load();
			const float share = shown.load();
			if (!draw || share <= 0.0f) {
				return;
			}
			if (share >= 1.0f) {
				draw();
				return;
			}
			std::array<int, std::size(screenLists)> before{};
			for (std::size_t i = 0; i < before.size(); ++i) {
				const auto list = screenLists[i] ? screenLists[i]() : nullptr;
				before[i] = list ? list->count : 0;
			}
			windowsDone.clear();
			elementShown = share;
			draw();
			for (std::size_t i = 0; i < before.size(); ++i) {
				if (const auto list = screenLists[i] ? screenLists[i]() : nullptr) {
					FadeFrom(*list, before[i]);
				}
			}
			elementShown = 1.0f;
		}

		constexpr auto kDrawElement = []<std::size_t... N>(std::index_sequence<N...>) {
			return std::array<Draw, sizeof...(N)>{ &DrawElement<N>... };
		}(std::make_index_sequence<kElements>{});

		std::int64_t RegisterDetour(Draw a_draw)
		{
			const auto module = Hook::ModuleOf(reinterpret_cast<const void*>(a_draw));
			if (!module || module == Hook::ModuleOf(&shown)) {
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
		bool showing = true;   // what the answer really is

		template <class F>
		void Outside(F&& a_func)
		{
			const auto ui = Gone() ? RE::UI::GetSingleton() : nullptr;
			if (!ui || between) {
				a_func();
				return;
			}
			showing = ui->IsShowingMenus();
			between = true;
			ui->ShowMenus(false);
			a_func();
			ui->ShowMenus(showing);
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
			ui->ShowMenus(showing);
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
		// While it all fades they draw as always, and the picture from before is laid over that; the game's own part in the middle
		// of it isn't touched.
		ScreenMix mix;
		ScreenMix layerMix;
		bool      mixing = false;  // in other mods' hooks
		bool      used = false;

		ID3D11DeviceContext* Context()
		{
			const auto renderer = RE::BSGraphics::Renderer::GetSingleton();
			return renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
		}

		void InnerDisplay(RE::IMenu* a_menu)
		{
			if (mixing) {
				mix.Mix(1.0f - shown.load());
				innerDisplay(a_menu);
				mix.Keep(Context());
				return;
			}
			Inside([&] { innerDisplay(a_menu); });
		}
		void OuterDisplay(RE::IMenu* a_menu)
		{
			const float share = shown.load();
			const bool  fades = share > 0.0f && share < 1.0f && !mixing;
			const bool  kept = fades && mix.Keep(Context());
			if (static bool told = false; fades && !std::exchange(told, true)) {
				logs::info("What other mods draw on the HUD {}", kept ? "fades with it" : "can't fade here: it goes and comes at once");
			}
			if (kept) {
				used = true;
				mixing = true;
				outerDisplay(a_menu);
				mixing = false;
				mix.Mix(1.0f - share);
				return;
			}
			if (used && share >= 1.0f) {
				used = false;
				mix.Drop();
				layerMix.Drop();
			}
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

		// ---- mods' own menus: they draw in their PostDisplay (some show themselves again every frame, so it isn't left to them)

		struct Layer
		{
			std::atomic<std::uintptr_t> table{ 0 };
			Display                     draw{ nullptr };
		};
		std::array<Layer, 64>                   layers;  // one for each class
		std::array<std::atomic<RE::IMenu*>, 64> gone{};
		std::mutex                              layersLock;

		void DisplayLayer(RE::IMenu* a_menu)
		{
			const float share = shown.load();
			const bool  fades = share < 1.0f && std::ranges::any_of(gone, [&](const auto& a_gone) { return a_gone.load() == a_menu; });
			if (fades && share <= 0.0f) {
				return;
			}
			const auto table = *reinterpret_cast<const std::uintptr_t*>(a_menu);
			for (const auto& layer : layers) {
				if (layer.table.load() == table) {
					const bool kept = fades && !a_menu->uiMovie && layerMix.Keep(Context());
					layer.draw(a_menu);
					if (kept) {
						used = true;
						layerMix.Mix(1.0f - share);
					}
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
			const auto find = [&](const char* a_name) { return GetProcAddress(module, a_name); };
			screenLists[0] = reinterpret_cast<List>(find("igGetBackgroundDrawList_Nil"));
			screenLists[1] = reinterpret_cast<List>(find("igGetForegroundDrawList_Nil"));
			windowList = reinterpret_cast<List>(find("igGetWindowDrawList"));
			const auto attach = [&](const char* a_name, End a_ours, End& a_original) {
				if (const auto end = find(a_name); end && windowList) {
					Hook::AttachTo(reinterpret_cast<std::uintptr_t>(end), reinterpret_cast<void*>(a_ours), reinterpret_cast<void**>(&a_original), a_name);
				}
			};
			attach("igEnd", &EndWindow, endWindow);
			attach("igEndChild", &EndChild, endChild);
		}
	}

	bool AddLayer(RE::IMenu& a_menu)
	{
		const auto table = *reinterpret_cast<const std::uintptr_t*>(&a_menu);
		const auto module = Hook::ModuleOf(reinterpret_cast<const void*>(table));
		if (!module || module == GetModuleHandleW(nullptr) || module == Hook::ModuleOf(&shown)) {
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

	void Set(float a_shown) { shown = a_shown; }

	void Tick()
	{
		// (only now has every mod put its hooks in place)
		if (shown.load() < 1.0f && !outside) {
			outside = true;
			const auto table = REL::Relocation<std::uintptr_t>{ RE::VTABLE_HUDMenu[0] }.address();
			Replace(table, kAdvanceMovie, outerAdvance, &OuterAdvance);
			Replace(table, kPostDisplay, outerDisplay, &OuterDisplay);
		}
	}
}
