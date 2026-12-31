#pragma once

// While you read, the reading animation is the only one: the body is posed by Body, and what the game's or another mod's idle
// does beside the body is kept away here (starting at all, its sounds and steps, what it puts into the hands).
namespace Idles
{
	void Install();

	// Once a frame, after the player's update. a_reading: the hands are busy with the item. a_standing: the legs are ours too
	// (not sitting, not pushed about).
	void Tick(bool a_reading, bool a_standing);
}
