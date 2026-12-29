#pragma once

// Key codes as stored in the INI: keyboard = DirectInput scan code, mouse = 256 + button, gamepad = SKSE code 266-281
namespace Keys
{
	inline constexpr int kNone = -1;
	inline constexpr int kMouseBase = 256;

	int         Code(const RE::ButtonEvent* a_event);  // kNone for keys without a code (mouse wheel, ...)
	int         Code(RE::INPUT_DEVICE a_device, std::uint32_t a_id);
	std::string Name(int a_code);
	std::string Icon(int a_code, bool a_playStation);  // its file in the mod ImGui Icons ("" = none)
}
