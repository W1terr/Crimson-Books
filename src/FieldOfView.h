#pragma once

// The field of view while reading. Other mods zoom the camera when the Book Menu opens (Show Player In Inventory goes to 20
// degrees) and the game adds their zoom to its own; what the world camera finally gets is set here, in the function that
// gives it its field of view. Nobody's settings are changed: without a wanted view the camera gets what the game has for it.
namespace FieldOfView
{
	// What the world camera should show, as the tangent of half the angle from the top to the bottom of the screen (half
	// the screen's height at distance 1); nullopt = leave it. a_game: what the camera would get now, a_own: the game's own
	// field of view without what other mods add.
	using WantedFn = std::optional<float> (*)(float a_game, float a_own);

	void Install(WantedFn a_wanted);  // SKSE load
	void Update(bool a_inWorld);      // the player's update: sets it when the game itself doesn't this frame (a_inWorld: the player's body is there)

	// degrees across a 16:9 screen (the sliders, the game's own setting) <-> the tangent above
	float ToHalfHeight(float a_degrees);
	float ToDegrees(float a_halfHeight);

	float Shown();  // what the world camera has now, in those degrees
}
