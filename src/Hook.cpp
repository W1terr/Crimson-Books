#include "Hook.h"

#include <detours.h>

namespace Hook
{
	namespace
	{
		constexpr std::size_t kNearJump = 5;   // E9, distance
		constexpr std::size_t kFarJump = 14;   // FF 25 0, address
		constexpr std::size_t kLongest = 15;   // an instruction
		constexpr std::size_t kMoved = kFarJump + kLongest;

		void PutFarJump(std::byte* a_at, std::uintptr_t a_to)
		{
			constexpr std::uint8_t jump[]{ 0xFF, 0x25, 0, 0, 0, 0 };
			std::memcpy(a_at, jump, sizeof(jump));
			std::memcpy(a_at + sizeof(jump), &a_to, sizeof(a_to));
		}

		// another mod's hook is there already: where it goes
		std::uintptr_t JumpsTo(std::uintptr_t a_function)
		{
			const auto   bytes = reinterpret_cast<const std::uint8_t*>(a_function);
			std::int32_t distance = 0;
			if (bytes[0] == 0xE9) {
				std::memcpy(&distance, bytes + 1, sizeof(distance));
				return a_function + kNearJump + distance;
			}
			if (bytes[0] == 0xFF && bytes[1] == 0x25) {
				std::uintptr_t to = 0;
				std::memcpy(&distance, bytes + 2, sizeof(distance));
				std::memcpy(&to, reinterpret_cast<const void*>(a_function + 6 + distance), sizeof(to));
				return to;
			}
			return 0;
		}

		// ... and whose it is in the end (over the small jumps in memory of its own that most hooks go by)
		std::string OwnerOf(std::uintptr_t a_code)
		{
			for (int i = 0; i < 8 && a_code; ++i) {
				if (const auto module = ModuleOf(reinterpret_cast<const void*>(a_code))) {
					return NameOf(module);
				}
				a_code = JumpsTo(a_code);
			}
			return "?";
		}

		// Moves the function's first instructions to a_to, as many as a far jump covers: 0 if one of them can't be moved.
		// a_near: where the first instruction behind a near jump starts
		std::size_t Move(std::uintptr_t a_function, std::byte* a_to, std::size_t& a_near)
		{
			std::size_t moved = 0;
			while (moved < kFarJump) {
				const auto from = reinterpret_cast<std::uint8_t*>(a_function + moved);
				void*      target = nullptr;
				LONG       extra = 0;
				if (*from == 0xCC || *from == 0xC3 || *from == 0xC2) {
					return 0;  // (it ends here)
				}
				const auto next = static_cast<std::uint8_t*>(DetourCopyInstruction(a_to + moved, nullptr, from, &target, &extra));
				if (!next || next <= from || next > from + kLongest || extra != 0 || target != DETOUR_INSTRUCTION_TARGET_NONE) {
					return 0;  // (a jump or a call)
				}
				moved += static_cast<std::size_t>(next - from);
				if (a_near < kNearJump) {
					a_near = moved;
				}
			}
			return moved;
		}

		bool AttachWithDetours(std::uintptr_t a_function, void* a_detour, void** a_original, const char* a_name)
		{
			*a_original = reinterpret_cast<void*>(a_function);
			DetourTransactionBegin();
			DetourUpdateThread(GetCurrentThread());
			auto error = DetourAttach(a_original, a_detour);
			if (error != NO_ERROR) {
				DetourTransactionAbort();
			} else {
				error = DetourTransactionCommit();
			}
			if (error != NO_ERROR) {
				logs::error("Hook {} failed (Detours error {})", a_name, error);
				*a_original = nullptr;
				return false;
			}
			logs::info("Hooked {} (short)", a_name);
			return true;
		}
	}

	// Detours moves only the instructions its own 5 byte jump covers, and the original goes on right behind them. Another mod
	// that hooks the same function later with a 14 byte jump writes over that place, and the game crashes there (some builds of
	// Improved Camera do, for the camera's field of view). So as many instructions are moved as the longest jump covers.
	bool AttachTo(std::uintptr_t a_function, void* a_detour, void** a_original, const char* a_name)
	{
		const auto code = static_cast<std::byte*>(SKSE::GetTrampoline().allocate(kMoved + 2 * kFarJump));
		const auto ours = code + kMoved + kFarJump;
		const auto distance = reinterpret_cast<std::intptr_t>(ours) - static_cast<std::intptr_t>(a_function + kNearJump);
		const auto nearDistance = static_cast<std::int32_t>(distance);
		if (distance != nearDistance) {
			return AttachWithDetours(a_function, a_detour, a_original, a_name);
		}

		auto        original = JumpsTo(a_function);
		const bool  hooked = original != 0;
		std::size_t rest = 0;
		const auto  moved = hooked ? (rest = kNearJump) : Move(a_function, code, rest);
		if (moved == 0) {
			return AttachWithDetours(a_function, a_detour, a_original, a_name);
		}
		if (!hooked) {
			PutFarJump(code + moved, a_function + moved);
			original = reinterpret_cast<std::uintptr_t>(code);
		}
		PutFarJump(ours, reinterpret_cast<std::uintptr_t>(a_detour));
		*a_original = reinterpret_cast<void*>(original);

		// Only the instructions under the jump change. Those behind it stay as they are: another mod may bring its own copy of the
		// first ones and go on right there.
		std::array<std::uint8_t, kNearJump + kLongest> patch;
		patch.fill(0x90);
		patch[0] = 0xE9;
		std::memcpy(patch.data() + 1, &nearDistance, sizeof(nearDistance));
		REL::safe_write(a_function, patch.data(), rest);
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(a_function), rest);
		logs::info("Hooked {}{}", a_name, hooked ? std::format(" (the hook of {} was there, it goes on working)", OwnerOf(original)) : "");
		return true;
	}

	void* ModuleOf(const void* a_address)
	{
		HMODULE module = nullptr;
		if (a_address) {
			GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(a_address), &module);
		}
		return module;
	}

	std::string NameOf(void* a_module)
	{
		std::array<wchar_t, 1024> path{};
		const auto                length = a_module ? GetModuleFileNameW(static_cast<HMODULE>(a_module), path.data(), static_cast<DWORD>(path.size())) : 0;
		std::string               name;
		for (const auto letter : std::filesystem::path(std::wstring_view(path.data(), length)).stem().wstring()) {
			name += letter < 0x80 ? static_cast<char>(letter) : '?';
		}
		return name;
	}
}
