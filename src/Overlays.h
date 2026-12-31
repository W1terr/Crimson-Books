#pragma once

// What other mods draw over the game by themselves (hotbars, maps, gauges) goes while something is read. What brings the player
// messages stays: it is told apart by its name, there is no other sign.
namespace Overlays
{
	void Install();             // plugin load: before other mods hook the HUD
	void WatchMenuFramework();  // plugin load, and once all plugins are loaded: before mods give it what they draw

	bool TellsSomething(std::string_view a_name);  // a menu's or a plugin's
	// A mod's menu isn't drawn while the rest is gone: true if it is one. Without a movie it fades here too, a movie's alpha is
	// left to who asks.
	bool AddLayer(RE::IMenu& a_menu);
	void ForgetLayers();

	void Set(float a_shown);  // 0 = gone, 1 = as always; any thread
	void Tick();              // once a frame, main thread
}
