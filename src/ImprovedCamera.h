#pragma once

// Improved Camera shows the body in 1st person. Its version 2 lets the camera glide from 3rd to 1st person for 0.8 s and only
// then moves the body under the camera, but it draws the body all the while: after reading through the eyes (the game itself
// comes back from 3rd person then) the chest filled the view. The body isn't drawn until it is in its place, then it fades in.
// Without Improved Camera all of this does nothing.
namespace ImprovedCamera
{
	bool Loaded();
	void WentFirst();           // the game's camera was just sent to 1st person
	void Tick(float a_delta);   // once a frame, before the bodies are animated anew
	void ShowBody();            // right away (another reading, a menu, a loaded game)
}
