#include "EasyText.h"

#include "Hook.h"
#include "Settings.h"

#include <Windows.h>

namespace EasyText
{
	namespace
	{
		constexpr auto        kModule = L"Easy2Read.dll";
		constexpr std::size_t kPostDisplay = 0x06;

		std::atomic<int> told{ -1 };  // whether it can be used (-1: not looked at yet)

		using Display = void (*)(RE::IMenu*);
		using GetDescription_t = void(RE::TESDescription*, RE::BSString&, RE::TESForm*, std::uint32_t);

		// what the drawing gets instead of a Book Menu: there is nothing in it, and the game's own part never sees it
		alignas(16) std::array<std::byte, 0x200> noMenu{};

		Display                                 display{ nullptr };
		GetDescription_t*                       getDescription{ nullptr };
		RE::BSTEventSink<RE::MenuOpenCloseEvent>* menuSink{ nullptr };
		RE::BSTEventSink<RE::InputEvent*>*        inputSink{ nullptr };
		std::atomic<std::uint32_t>              keyboardKey{ 0 };
		std::atomic<std::uint32_t>              padKey{ 0 };
		std::atomic<bool>                       open{ false };

		// the text it gets for the book: the one on our pages (names filled in, or written by another mod)
		thread_local const RE::TESObjectBOOK* askedBook{ nullptr };
		thread_local const std::string*       answer{ nullptr };
		thread_local bool                     asked{ false };

		// where the drawing comes from: our own menu, or SKSE Menu Framework's screen elements should the game not draw that one
		constexpr auto kMenu = "CrimsonBooksText"sv;
		constexpr int  kPatience = 5;  // frames

		std::atomic<int>  waited{ 0 };  // frames since our menu drew
		std::atomic<bool> drawn{ false };

		std::uintptr_t Table() { return REL::Relocation<std::uintptr_t>{ RE::VTABLE_BookMenu[0] }.address(); }

		bool IsIts(const void* a_address)
		{
			const auto module = Hook::ModuleOf(a_address);
			return module && module == GetModuleHandleW(kModule);
		}

		void DisplayBookMenu(RE::IMenu* a_menu)
		{
			if (reinterpret_cast<const std::byte*>(a_menu) != noMenu.data()) {
				display(a_menu);
			}
		}

		void GetDescriptionDetour(RE::TESDescription* a_this, RE::BSString& a_out, RE::TESForm* a_parent, std::uint32_t a_field)
		{
			if (answer && a_this == static_cast<const RE::TESDescription*>(askedBook)) {
				asked = true;
				a_out = answer->c_str();
				return;
			}
			getDescription(a_this, a_out, a_parent, a_field);
		}

		void DrawWindow(const char* a_from)
		{
			const auto draw = *reinterpret_cast<Display*>(Table() + kPostDisplay * sizeof(void*));
			if (!IsIts(reinterpret_cast<const void*>(draw))) {
				return;
			}
			if (!drawn.exchange(true)) {
				logs::info("Easy2Read's text is drawn by {}", a_from);
			}
			draw(reinterpret_cast<RE::IMenu*>(noMenu.data()));
		}

		// Nothing but a place in the game's drawing of the menus: over the HUD, no movie, no keys, the game goes on
		class TextMenu : public RE::IMenu
		{
		public:
			TextMenu()
			{
				menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving);
			}

			static RE::IMenu* Create() { return new TextMenu(); }

			void PostDisplay() override
			{
				if (open) {
					waited = 0;
					DrawWindow("our own menu");
				}
			}
		};

		void ShowMenu(bool a_show)
		{
			if (const auto queue = RE::UIMessageQueue::GetSingleton()) {
				queue->AddMessage(kMenu, a_show ? RE::UI_MESSAGE_TYPE::kShow : RE::UI_MESSAGE_TYPE::kHide, nullptr);
			}
		}

		template <class Event>
		RE::BSTEventSink<Event>* SinkOf(RE::BSTEventSource<Event>* a_source)
		{
			if (!a_source) {
				return nullptr;
			}
			const RE::BSSpinLockGuard guard(a_source->lock);
			for (const auto sink : a_source->sinks) {
				if (sink && IsIts(*reinterpret_cast<void* const*>(sink))) {
					return sink;
				}
			}
			return nullptr;
		}

		std::string Trimmed(std::string_view a_text)
		{
			const auto from = a_text.find_first_not_of(" \t\r\n");
			return from == std::string_view::npos ? std::string{} : std::string(a_text.substr(from, a_text.find_last_not_of(" \t\r\n") - from + 1));
		}

		// Easy2Read.ini, section General. A number is decimal or 0x...
		void ReadKeys()
		{
			std::uint32_t keyboard = 33;
			std::uint32_t pad = 0x8000;
			bool          enabled = true;
			std::ifstream file(Settings::Path().parent_path() / "Easy2Read.ini");
			std::string   section;
			for (std::string line; std::getline(file, line);) {
				line = Trimmed(line.starts_with("\xEF\xBB\xBF") ? line.substr(3) : line);
				if (line.empty() || line[0] == ';' || line[0] == '#') {
					continue;
				}
				if (line[0] == '[') {
					section = line;
					continue;
				}
				const auto equals = line.find('=');
				if (equals == std::string::npos || _stricmp(section.c_str(), "[General]") != 0) {
					continue;
				}
				const auto key = Trimmed(std::string_view(line).substr(0, equals));
				const auto value = Trimmed(std::string_view(line).substr(equals + 1));
				const bool hex = value.starts_with("0x") || value.starts_with("0X");
				const auto number = static_cast<std::uint32_t>(std::strtoul(value.c_str(), nullptr, hex ? 16 : 10));
				if (_stricmp(key.c_str(), "ToggleKey") == 0) {
					keyboard = number;
				} else if (_stricmp(key.c_str(), "ControllerToggleButton") == 0) {
					pad = number;
				} else if (_stricmp(key.c_str(), "EnableOverlay") == 0 && !value.empty()) {
					enabled = std::string_view("tTyY1").contains(value[0]) || _stricmp(value.c_str(), "on") == 0;
				}
			}
			keyboardKey = enabled ? keyboard : 0;
			padKey = enabled ? pad : 0;
		}

		void Tell(bool a_opening)
		{
			RE::MenuOpenCloseEvent event{};
			event.menuName = RE::BookMenu::MENU_NAME;
			event.opening = a_opening;
			menuSink->ProcessEvent(&event, nullptr);
		}

		void Send(RE::InputEvent* a_event)
		{
			RE::InputEvent* const event = a_event;
			inputSink->ProcessEvent(&event, nullptr);
		}

		void SetBook(RE::TESObjectBOOK* a_book)
		{
			static REL::Relocation<RE::TESObjectBOOK**> book{ RELOCATION_ID(519295, 405835) };  // (BookMenu::GetTargetForm)
			*book = a_book;
		}
	}

	void Install()
	{
		if (!GetModuleHandleW(kModule)) {
			return;
		}
		const auto slot = Table() + kPostDisplay * sizeof(void*);
		display = *reinterpret_cast<Display*>(slot);
		REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(&DisplayBookMenu));
		Hook::Attach(getDescription, &GetDescriptionDetour, REL::RelocationID(14399, 14552), "the books' texts (for Easy2Read)");
		const auto table = Table();
		std::memcpy(noMenu.data(), &table, sizeof(table));
	}

	void Register()
	{
		if (const auto ui = display ? RE::UI::GetSingleton() : nullptr) {
			ui->Register(kMenu, TextMenu::Create);
		}
	}

	bool There() { return GetModuleHandleW(kModule) != nullptr; }
	bool Works() { return display && getDescription && told != 0; }

	bool Ready()
	{
		menuSink = nullptr;
		inputSink = nullptr;
		keyboardKey = 0;
		padKey = 0;
		if (!display || !getDescription) {
			return false;
		}
		const auto ui = RE::UI::GetSingleton();
		const bool draws = IsIts(*reinterpret_cast<void* const*>(Table() + kPostDisplay * sizeof(void*)));
		menuSink = ui ? SinkOf(ui->GetEventSource<RE::MenuOpenCloseEvent>()) : nullptr;
		inputSink = SinkOf<RE::InputEvent*>(RE::BSInputDeviceManager::GetSingleton());
		const bool ready = draws && menuSink && inputSink;
		if (ready) {
			ReadKeys();
		}
		if (told.exchange(ready) != static_cast<int>(ready)) {
			if (ready) {
				logs::info("Easy2Read is there: key {}, gamepad 0x{:X} (0: none) show its text while something is read", keyboardKey.load(), padKey.load());
			} else {
				logs::warn("Easy2Read is there but can't be used (draws {}, menus {}, keys {}): it has to be 2.0 or later", draws, menuSink != nullptr, inputSink != nullptr);
			}
		}
		return ready && (keyboardKey || padKey);
	}

	std::uint32_t Key(RE::INPUT_DEVICE a_device)
	{
		return a_device == RE::INPUT_DEVICE::kKeyboard ? keyboardKey.load() : a_device == RE::INPUT_DEVICE::kGamepad ? padKey.load() : 0;
	}

	bool Open(RE::TESObjectBOOK* a_book, const std::string& a_text, RE::INPUT_DEVICE a_device)
	{
		const auto key = Key(a_device);
		if (open || !a_book || !key || !menuSink || !inputSink) {
			return false;
		}
		static RE::ButtonEvent* const press = RE::ButtonEvent::Create(RE::INPUT_DEVICE::kKeyboard, ""sv, 0, 1.0f, 0.0f);
		if (!press) {
			return false;
		}
		SetBook(a_book);
		askedBook = a_book;
		answer = &a_text;
		Send(nullptr);  // (with the menu closed it hides what it may still show)
		Tell(true);
		asked = false;
		press->device = a_device;
		press->SetIDCode(key);
		Send(press);
		answer = nullptr;
		askedBook = nullptr;
		open = true;
		if (!asked) {  // (it asks for the text when it shows it)
			logs::warn("Easy2Read didn't show the text of {} with the key {}: was it changed there without saving?", a_book->GetName(), key);
			Close();
			return false;
		}
		drawn = false;
		waited = 0;
		ShowMenu(true);
		logs::info("Easy2Read shows the text of {}", a_book->GetName());
		return true;
	}

	void Close()
	{
		if (!open.exchange(false)) {
			return;
		}
		ShowMenu(false);
		Tell(false);
		Send(nullptr);
		if (asked && !drawn) {
			logs::warn("Easy2Read's text was never drawn");
		}
		logs::debug("Easy2Read's text is closed");
	}

	bool IsOpen() { return open; }

	void DrawElsewhere()
	{
		if (open && ++waited > kPatience) {
			DrawWindow("SKSE Menu Framework");
		}
	}
}
