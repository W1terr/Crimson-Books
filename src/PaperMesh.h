#pragma once

#include "MathUtil.h"

// The bones a letter's sheet bends with (res\meshes\CrimsonBooks\PaperBones.nif has the same ones: tools\make_paper.py) and
// how its vertices hang on them. The game's letters have four bones, only for folding in half: a row of ours takes the place
// of each, so folding looks as before, and the rows and columns between them let the paper bend. No engine code in here.
// All in the model's space with the letter unfolded.
namespace PaperMesh
{
	using RE::NiPoint3;

	inline constexpr int   kColumns = 5;
	inline constexpr int   kRows = 10;
	inline constexpr int   kBones = kColumns * kRows;
	inline constexpr float kHalfWidth = 8.4f;
	inline constexpr float kMiddle = 0.15f;  // between its two sides
	inline constexpr std::array<float, kRows> kRowAt{ -11.1f, -8.25f, -5.4f, -2.55f, -0.25f, 0.1f, 2.7f, 5.5f, 8.3f, 11.1f };

	// the game's own bones (each row folds with one of them)
	inline constexpr std::array<const char*, 4> kFoldBones{ "Note Root", "Note Fold1", "Note Fold2", "Note Fold3" };
	inline constexpr std::array<int, kRows>     kRowFold{ 0, 0, 0, 0, 1, 2, 3, 3, 3, 3 };

	inline NiPoint3 Rest(int a_bone)
	{
		return { (static_cast<float>(a_bone % kColumns) / (kColumns - 1) * 2.0f - 1.0f) * kHalfWidth, kRowAt[a_bone / kColumns], kMiddle };
	}

	struct Influence
	{
		std::array<std::uint8_t, 4> bones{};
		std::array<float, 4>        weights{};
	};

	// a point of the sheet between its four bones
	inline Influence Weights(const NiPoint3& a_point)
	{
		const float x = std::clamp((a_point.x / kHalfWidth + 1.0f) * 0.5f, 0.0f, 1.0f) * (kColumns - 1);
		const int   column = std::min(static_cast<int>(x), kColumns - 2);
		int         row = 0;
		while (row < kRows - 2 && a_point.y > kRowAt[row + 1]) {
			++row;
		}
		const float u = x - static_cast<float>(column);
		const float v = std::clamp((a_point.y - kRowAt[row]) / (kRowAt[row + 1] - kRowAt[row]), 0.0f, 1.0f);
		Influence   result;
		for (int k = 0; k < 4; ++k) {
			result.bones[k] = static_cast<std::uint8_t>((row + (k >> 1)) * kColumns + column + (k & 1));
			result.weights[k] = ((k & 1) ? u : 1.0f - u) * ((k >> 1) ? v : 1.0f - v);
		}
		return result;
	}

	// Every triangle in four (the game's sheet has few points between its edges: it would bend in facets): a_triangles
	// becomes the new list; the returned pairs are the vertices whose middles are the new vertices, from a_count on
	inline std::vector<std::pair<std::uint16_t, std::uint16_t>> Split(std::vector<std::uint16_t>& a_triangles, std::uint32_t a_count)
	{
		std::vector<std::pair<std::uint16_t, std::uint16_t>> middles;
		std::map<std::pair<std::uint16_t, std::uint16_t>, std::uint16_t> known;
		const auto middle = [&](std::uint16_t a_a, std::uint16_t a_b) {
			const auto edge = std::minmax(a_a, a_b);
			const auto [entry, added] = known.try_emplace({ edge.first, edge.second }, static_cast<std::uint16_t>(a_count + middles.size()));
			if (added) {
				middles.emplace_back(edge.first, edge.second);
			}
			return entry->second;
		};
		std::vector<std::uint16_t> triangles;
		triangles.reserve(a_triangles.size() * 4);
		for (std::size_t i = 0; i + 2 < a_triangles.size(); i += 3) {
			const auto a = a_triangles[i];
			const auto b = a_triangles[i + 1];
			const auto c = a_triangles[i + 2];
			const auto ab = middle(a, b);
			const auto bc = middle(b, c);
			const auto ca = middle(c, a);
			for (const auto index : { a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca }) {
				triangles.push_back(index);
			}
		}
		a_triangles = std::move(triangles);
		return middles;
	}
}
