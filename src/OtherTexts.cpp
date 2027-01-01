#include "OtherTexts.h"

#include <Windows.h>

#include "Hook.h"

#undef GetObject

namespace OtherTexts
{
	namespace
	{
		struct Writer
		{
			std::string_view mark;  // the book's description
			const wchar_t*   dll;
		};
		constexpr Writer kWriters[]{ { "#AlchemistJournal", L"AlchemistJournal.dll" } };

		// what the Book Menu calls for its text (the writers hook it), and what they give the text to: the menu's movie
		constexpr REL::RelocationID kSetBookText{ 50123, 51054 };
		constexpr REL::RelocationID kInvokeNoReturn{ 80547, 82665 };

		using SetBookText_t = void(void*);
		using Invoke_t = void(RE::GFxMovieView*, const char*, const RE::GFxValue*, std::uint32_t);
		Invoke_t* invoke{ nullptr };

		thread_local std::optional<std::string>* asked{ nullptr };  // we ask: the text goes here, not to a movie

		bool Same(std::string_view a_left, std::string_view a_right)
		{
			return std::ranges::equal(a_left, a_right, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
		}

		const Writer* WriterOf(std::string_view a_description)
		{
			const auto found = std::ranges::find_if(kWriters, [&](const Writer& a_writer) { return Same(a_writer.mark, a_description); });
			return found != std::end(kWriters) ? found : nullptr;
		}

		// (the name of the movie's function, the text, whether it is a note)
		void Keep(const RE::GFxValue* a_args, std::uint32_t a_count)
		{
			for (std::uint32_t i = 0; a_args && i + 1 < a_count; ++i) {
				if (a_args[i].IsString() && a_args[i + 1].IsString() && std::string_view(a_args[i].GetString()) == "SetBookText") {
					*asked = a_args[i + 1].GetString();
				}
			}
		}

		void InvokeDetour(RE::GFxMovieView* a_view, const char* a_name, const RE::GFxValue* a_args, std::uint32_t a_count)
		{
			if (asked) {
				Keep(a_args, a_count);
				return;
			}
			invoke(a_view, a_name, a_args, a_count);
		}

		// The function has a hook at its start. Without one the game itself would answer, and it needs the real menu.
		bool Hooked(std::uintptr_t a_function)
		{
			const auto bytes = reinterpret_cast<const std::uint8_t*>(a_function);
			return bytes[0] == 0xE9 || (bytes[0] == 0xFF && bytes[1] == 0x25);
		}

		// In the menu's place: nothing but a movie that isn't there and whether it is a note. A writer that calls the movie itself
		// ends in Movie::Call or Movie::Other.
		struct Movie
		{
			static bool Call(Movie*, const char* a_name, RE::GFxValue*, const RE::GFxValue* a_args, std::uint32_t a_count)
			{
				if (asked && a_name && std::string_view(a_name) == "SetBookText" && a_count > 0 && a_args && a_args[0].IsString()) {
					*asked = a_args[0].GetString();
				} else if (asked) {
					Keep(a_args, a_count);
				}
				return true;
			}
			static std::uintptr_t Other() { return 0; }

			Movie()
			{
				functions.fill(reinterpret_cast<void*>(&Other));
				functions[kInvoke] = reinterpret_cast<void*>(&Call);
			}

			static constexpr std::size_t kInvoke = 0x17;  // (GFxMovie::Invoke)
			std::array<void*, 0x60>      functions;
			void**                       table{ functions.data() };
			std::array<std::uint64_t, 8> nothing{};
		};
	}

	bool There()
	{
		return std::ranges::any_of(kWriters, [](const Writer& a_writer) { return GetModuleHandleW(a_writer.dll) != nullptr; });
	}

	bool Works() { return invoke && Hooked(kSetBookText.address()); }

	void Install()
	{
		if (There()) {
			Hook::Attach(invoke, &InvokeDetour, kInvokeNoReturn, "the texts of other mods' books");
		}
	}

	bool Is(std::string_view a_description) { return WriterOf(a_description) != nullptr; }

	std::optional<std::string> Ask(const std::string& a_description, bool a_note)
	{
		const auto writer = WriterOf(a_description);
		if (!writer || !invoke || !GetModuleHandleW(writer->dll) || !Hooked(kSetBookText.address())) {
			return std::nullopt;
		}
		constexpr std::size_t                           kData = 0x50;  // (BookMenu::RUNTIME_DATA)
		static Movie                                    movie;
		alignas(16) static std::array<std::byte, 0x200> menu;
		menu.fill(std::byte{ 0 });
		void* const view = &movie.table;
		std::memcpy(menu.data() + kData + offsetof(RE::BookMenu::RUNTIME_DATA, book), &view, sizeof(view));
		menu[kData + offsetof(RE::BookMenu::RUNTIME_DATA, isNote)] = std::byte{ a_note };

		RE::BookMenu::GetDescription() = a_description.c_str();  // (they look there which book it is)
		std::optional<std::string> text;
		asked = &text;
		reinterpret_cast<SetBookText_t*>(kSetBookText.address())(menu.data());
		asked = nullptr;
		return text;
	}
}
