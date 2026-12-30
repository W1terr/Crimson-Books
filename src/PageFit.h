#pragma once

#include "MathUtil.h"

// The left arm comes round the lower edge of an open book's left page: the cuffs and straps of most gauntlets cut through its corner.
// Here is how far the hand has to go down and back until they don't. No engine code in here (it is tested outside the game). The
// book's space: x right, y up the page, z to the reader.
namespace PageFit
{
	using NiPoint3 = RE::NiPoint3;

	// what is worn on the arm and the hand, as they hold the book
	struct Arm
	{
		std::vector<NiPoint3>                     points;
		std::vector<std::array<std::uint32_t, 3>> triangles;
	};

	struct Result
	{
		NiPoint3 shift;
		float    over{ 0.0f };     // it came so far over the lower edge
		float    through{ -9.0f };  // the fingers behind the page: so far in front of it
	};

	// the left page of the game's own books, open: it rises to the spine
	constexpr float kLeft = -26.4f;
	constexpr float kSpine = -9.6f;
	constexpr float kLower = -11.0f;
	constexpr float kUpper = 11.2f;
	constexpr float kRise = 0.2f;
	constexpr float kHeight = 4.46f;

	constexpr float kUnder = -0.5f;  // of the page's surface: from in the cover to a little in front
	constexpr float kFront = 0.3f;
	constexpr float kFingers = 6.0f;  // over the lower edge: from here on it's fingers behind the book
	constexpr float kGap = 0.2f;
	constexpr float kMostDown = 4.5f;
	constexpr float kMostBack = 1.2f;

	inline float Above(const NiPoint3& a_point) { return a_point.z - (kRise * a_point.x + kHeight); }

	inline Result Solve(const Arm& a_arm)
	{
		Result result;
		for (const auto& point : a_arm.points) {
			const float above = Above(point);
			if (point.x > kLeft && point.x < kSpine && point.y > kLower + kFingers && point.y < kUpper && above < 2.0f) {
				result.through = std::max(result.through, above);
			}
		}
		if (result.through > kUnder) {
			result.shift.z = -std::min(result.through + 0.6f, kMostBack);
		}
		const auto look = [&](const NiPoint3& a_from, const NiPoint3& a_to) {
			const float from = Above(a_from) + result.shift.z;
			const float to = Above(a_to) + result.shift.z;
			if (std::max(from, to) < kUnder || std::min(from, to) > kFront) {
				return;
			}
			const float all = to - from;
			for (const float height : { kUnder, kFront }) {
				const float t = std::abs(all) > 1e-5f ? std::clamp((height - from) / all, 0.0f, 1.0f) : 0.0f;
				const auto  at = a_from + (a_to - a_from) * t;
				if (at.x > kLeft && at.x < kSpine && at.y < kLower + kFingers) {
					result.over = std::max(result.over, at.y - kLower + kGap);
				}
			}
		};
		for (const auto& [a, b, c] : a_arm.triangles) {
			look(a_arm.points[a], a_arm.points[b]);
			look(a_arm.points[b], a_arm.points[c]);
			look(a_arm.points[c], a_arm.points[a]);
		}
		result.shift.y = -std::min(result.over, kMostDown);
		return result;
	}
}
