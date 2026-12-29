#pragma once

#include "MathUtil.h"

// Thick gloves, and those that hang all four fingers on one finger's bones, came through the letter: the fingers that do are
// turned at their knuckles, as little as it takes, until they lie behind it. No engine code in here (it is tested outside the
// game). The sheet's space: x right, y up, z to the reader, its middle at 0.
namespace FingerFit
{
	using NiPoint3 = RE::NiPoint3;
	using NiMatrix3 = RE::NiMatrix3;

	constexpr int kFingers = 4;  // without the thumb: it lies on the front

	// a vertex of the glove: the parts of it that go with the hand (and thumb), and with each finger
	struct Vertex
	{
		NiPoint3                       rest;  // (already weighted)
		std::array<NiPoint3, kFingers> with;  // seen from the finger's knuckle, weighted
		std::array<float, kFingers>    weight{};
	};

	struct Hand
	{
		std::array<NiPoint3, kFingers> knuckles{};
		std::vector<Vertex>            vertices;
	};

	struct Result
	{
		std::array<NiMatrix3, kFingers> turn;        // about the knuckles
		std::array<float, kFingers>     angle{};     // radians
		float                           before{ 0.0f };  // the farthest a finger is out in front
		float                           after{ 0.0f };
	};

	constexpr float kLetThrough = 0.05f;  // up to here nothing is done
	constexpr float kBehind = -0.12f;     // else this far behind
	constexpr float kEnough = -0.08f;
	constexpr float kMostTurn = 35.0f * 3.14159265f / 180.0f;
	constexpr float kMostStep = 0.06f;
	constexpr int   kMostSteps = 150;

	inline NiPoint3 Place(const Hand& a_hand, const Vertex& a_vertex, const std::array<NiMatrix3, kFingers>& a_turn)
	{
		NiPoint3 at = a_vertex.rest;
		for (int f = 0; f < kFingers; ++f) {
			if (a_vertex.weight[f] > 0.0f) {
				at += a_hand.knuckles[f] * a_vertex.weight[f] + a_turn[f] * a_vertex.with[f];
			}
		}
		return at;
	}

	inline Result Solve(const Hand& a_hand, float a_halfWidth, float a_halfHeight)
	{
		using namespace MathUtil;
		Result result;
		const auto worst = [&](NiPoint3& a_at) -> const Vertex* {
			const Vertex* found = nullptr;
			for (const auto& vertex : a_hand.vertices) {
				const auto at = Place(a_hand, vertex, result.turn);
				if (std::abs(at.x) < a_halfWidth && std::abs(at.y) < a_halfHeight && (!found || at.z > a_at.z)) {
					found = &vertex;
					a_at = at;
				}
			}
			return found;
		};
		NiPoint3 at;
		auto     vertex = worst(at);
		result.before = result.after = vertex ? at.z : kBehind;
		if (!vertex || at.z <= kLetThrough) {
			return result;
		}
		for (int step = 0; step < kMostSteps && vertex && at.z > kEnough; ++step) {
			// the fingers it hangs on, each turned the shortest way back
			std::array<NiPoint3, kFingers> pull{};
			float                          sum = 0.0f;
			for (int f = 0; f < kFingers; ++f) {
				if (vertex->weight[f] > 0.0f) {
					const NiPoint3 arm = result.turn[f] * vertex->with[f];
					pull[f] = { arm.y, -arm.x, 0.0f };
					sum += pull[f].Dot(pull[f]);
				}
			}
			const float amount = (at.z - kBehind) / std::max(sum, 0.5f);
			bool        moved = false;
			for (int f = 0; f < kFingers; ++f) {
				const float length = pull[f].Length();
				if (length < 1e-4f) {
					continue;
				}
				const auto  turn = AxisAngle(pull[f] / -length, std::min(amount * length, kMostStep)) * result.turn[f];
				const float angle = std::acos(std::clamp((turn.entry[0][0] + turn.entry[1][1] + turn.entry[2][2] - 1.0f) * 0.5f, -1.0f, 1.0f));
				if (angle <= kMostTurn) {
					result.turn[f] = turn;
					result.angle[f] = angle;
					moved = true;
				}
			}
			if (!moved) {
				break;
			}
			vertex = worst(at);
		}
		result.after = vertex ? at.z : kBehind;
		return result;
	}
}
