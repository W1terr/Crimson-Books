#include "BookEvents.h"

#include "Hook.h"

#include <Windows.h>

#include <intrin.h>

namespace BookEvents
{
	namespace
	{
		using IsMenuOpen_t = bool(RE::UI*, const RE::BSFixedString&);

		IsMenuOpen_t*     isMenuOpen{ nullptr };
		void*             skse{ nullptr };
		std::atomic<bool> open{ false };

		void* FindSkse()
		{
			const auto version = REL::Module::get().version();
			const auto name = std::format(L"skse64_{}_{}_{}.dll", version.major(), version.minor(), version.patch());
			return GetModuleHandleW(name.c_str());
		}

		__declspec(noinline) bool IsMenuOpenDetour(RE::UI* a_ui, const RE::BSFixedString& a_menu)
		{
			if (open && a_menu == RE::BookMenu::MENU_NAME && Hook::ModuleOf(_ReturnAddress()) == skse) {
				return true;
			}
			return isMenuOpen(a_ui, a_menu);
		}

		bool Tell(bool a_opening)
		{
			const auto  ui = RE::UI::GetSingleton();
			auto* const source = ui ? ui->GetEventSource<RE::MenuOpenCloseEvent>() : nullptr;
			if (!source || !skse) {
				return false;
			}
			std::vector<RE::BSTEventSink<RE::MenuOpenCloseEvent>*> sinks;
			{
				const RE::BSSpinLockGuard guard(source->lock);
				for (const auto sink : source->sinks) {
					if (sink && Hook::ModuleOf(*reinterpret_cast<void* const*>(sink)) == skse) {
						sinks.push_back(sink);
					}
				}
			}
			RE::MenuOpenCloseEvent event{};
			event.menuName = RE::BookMenu::MENU_NAME;
			event.opening = a_opening;
			for (const auto sink : sinks) {
				sink->ProcessEvent(&event, source);
			}
			return !sinks.empty();
		}
	}

	void Install()
	{
		skse = FindSkse();
		if (!skse) {
			logs::warn("SKSE's own file wasn't found: scripts don't hear when a book in the hands is closed");
			return;
		}
		Hook::Attach(isMenuOpen, &IsMenuOpenDetour, REL::RelocationID(79937, 82074), "the question for open menus (for scripts)");
	}

	void Opened()
	{
		if (!open.exchange(true)) {
			if (Tell(true)) {
				logs::debug("Scripts are told: the book is open");
			} else {
				logs::info("Scripts can't be told that the book is open: SKSE doesn't listen");
			}
		}
	}

	void Closed()
	{
		if (open.exchange(false)) {
			Tell(false);
			logs::debug("Scripts are told: the book is closed");
		}
	}

	bool IsOpen() { return open; }
	void Forget() { open = false; }
}
