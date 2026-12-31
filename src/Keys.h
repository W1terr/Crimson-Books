#pragma once

// Key codes as stored in the INI: keyboard = DirectInput scan code, mouse = 256 + button, gamepad = SKSE code 266-281
namespace Keys
{
	inline constexpr int kNone = -1;
	inline constexpr int kMouseBase = 256;

	enum : int  // SKSE's gamepad codes
	{
		kPadB = 277,
		kPadLT = 280,
		kPadRT = 281
	};

	enum class Pad : int
	{
		kAuto,  // what the game takes it for
		kXbox,
		kPlayStation
	};

	int         Code(const RE::ButtonEvent* a_event);  // kNone for keys without a code (mouse wheel, ...)
	int         Code(RE::INPUT_DEVICE a_device, std::uint32_t a_id);
	int         MappedCode(RE::INPUT_DEVICE a_device, std::uint32_t a_key);  // a key of the game's control map
	std::string PadText();  // for the log: how the gamepad is read
	bool        PlayStation(Pad a_wanted);  // whose buttons are shown
	std::string Name(int a_code, bool a_playStation = false);
	std::string Icon(int a_code, bool a_playStation);  // its file in the mod ImGui Icons ("" = none)
}
