#pragma once

// What other mods draw over the game by themselves (hotbars, maps, gauges) goes while something is read. What brings the player
// messages stays: it is told apart by its name, there is no other sign.
namespace Overlays
{
	void Install();             // plugin load: before other mods hook the HUD
	void WatchMenuFramework();  // plugin load, and once all plugins are loaded: before mods give it what they draw

	bool TellsSomething(std::string_view a_name);  // a menu's or a plugin's
	bool AddLayer(RE::IMenu& a_menu);              // a menu without a movie draws itself: true if it goes with the rest
	void ForgetLayers();

	void Set(bool a_hidden);  // any thread
	void Tick();              // once a frame, main thread
}
