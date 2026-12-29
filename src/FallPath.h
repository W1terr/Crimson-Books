#pragma once

#include "MathUtil.h"

// Let go beside the hip, an item starts inside the space the game keeps for your body: that pushed it out, 40 to 150 units to the
// side before it reached the ground. Here it keeps to its own way down and stays where it lands; how it falls and what it lands on
// is the physics' own.
class FallPath
{
public:
	using NiPoint3 = RE::NiPoint3;

	void Start(const NiPoint3& a_center, const NiPoint3& a_velocity)
	{
		*this = {};
		from = rest = Level(a_center);
		way = Level(a_velocity);
		on = true;
	}
	void Stop() { on = false; }
	bool On() const { return on; }

	static constexpr float kBounce = 40.0f;  // up again at most (units a second)

	// the speed to the sides it should have, by where its middle is and how fast it goes
	NiPoint3 Step(const NiPoint3& a_center, const NiPoint3& a_velocity, float a_delta)
	{
		time += a_delta;
		const NiPoint3 center = Level(a_center);
		if (landed < 0.0f && time > kFallsFirst && a_velocity.z > -kStopped) {
			landed = time;
			rest = center;
		}
		if (landed >= 0.0f && time > landed + kSettles) {
			// (still too near to your feet: it slides out slowly instead of being flung)
			on = time < landed + kSettles + kDrifts;
			const NiPoint3 now = Level(a_velocity);
			const float    fast = now.Length();
			return fast > kDriftSpeed ? now * (kDriftSpeed / fast) : now;
		}
		const NiPoint3 off = (landed < 0.0f ? from + way * time : rest) - center;
		pushed = std::max(pushed, off.Length());
		if (off.Length() > kGiveUp || time > kLongest) {
			on = false;  // (a wall is in the way; it falls down a cliff)
			return Level(a_velocity);
		}
		NiPoint3    back = off * (kBack / std::max(a_delta, 1.0f / 240.0f));
		const float speed = back.Length();
		if (speed > kBackSpeed) {
			back = back * (kBackSpeed / speed);
		}
		return (landed < 0.0f ? way : NiPoint3{}) + back;
	}

	float Pushed() const { return pushed; }  // how far off its way it was at most
	float Landed() const { return landed; }  // seconds, -1: it didn't

private:
	static constexpr float kFallsFirst = 0.08f;
	static constexpr float kStopped = 40.0f;     // slower down than this: it has landed
	static constexpr float kSettles = 0.3f;
	static constexpr float kDrifts = 1.2f;
	static constexpr float kDriftSpeed = 25.0f;
	static constexpr float kLongest = 1.5f;
	static constexpr float kBack = 0.6f;         // so much of the way back in one frame
	static constexpr float kBackSpeed = 200.0f;
	static constexpr float kGiveUp = 25.0f;

	static NiPoint3 Level(const NiPoint3& a_point) { return { a_point.x, a_point.y, 0.0f }; }

	NiPoint3 from;
	NiPoint3 way;
	NiPoint3 rest;
	float    time{ 0.0f };
	float    landed{ -1.0f };
	float    pushed{ 0.0f };
	bool     on{ false };
};
