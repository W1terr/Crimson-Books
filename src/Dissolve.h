#pragma once

// The order in which the points of a dissolving surface go: a tile of noise, big patches with a fine grain, every value of
// 1..255 as often as any other (so what is left shrinks evenly). The pictures of the book get it as their alpha (Pages.cpp),
// the specks are born where a point goes (Tome.cpp). Pure functions, no game types.
namespace Dissolve
{
	inline constexpr int   kSide = 512;
	inline constexpr float kRepeats = 2.0f;  // tiles over a texture

	inline const std::vector<std::uint8_t>& Tile()
	{
		static const std::vector<std::uint8_t> tile = [] {
			const auto hash = [](std::uint32_t a_x, std::uint32_t a_y, std::uint32_t a_seed) {
				std::uint32_t h = a_x * 374761393u + a_y * 668265263u + a_seed * 2246822519u;
				h = (h ^ (h >> 13)) * 1274126177u;
				return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFF) / 16777215.0f;
			};
			constexpr std::size_t count = static_cast<std::size_t>(kSide) * kSide;
			std::vector<float>    sum(count);
			// (cells across the tile, how much)
			constexpr std::pair<int, float> octaves[]{ { 8, 1.0f }, { 16, 0.7f }, { 32, 0.5f }, { 64, 0.4f }, { 128, 0.3f } };
			std::uint32_t                   seed = 1;
			for (const auto& [cells, much] : octaves) {
				const int cell = kSide / cells;
				for (int y = 0; y < kSide; ++y) {
					const auto  row = static_cast<std::uint32_t>(y / cell);
					const float fy = (static_cast<float>(y % cell) + 0.5f) / static_cast<float>(cell);
					const float ty = fy * fy * (3.0f - 2.0f * fy);
					for (int x = 0; x < kSide; ++x) {
						const auto  column = static_cast<std::uint32_t>(x / cell);
						const float fx = (static_cast<float>(x % cell) + 0.5f) / static_cast<float>(cell);
						const float tx = fx * fx * (3.0f - 2.0f * fx);
						const auto  at = [&](std::uint32_t a_x, std::uint32_t a_y) {
                            return hash((column + a_x) % static_cast<std::uint32_t>(cells), (row + a_y) % static_cast<std::uint32_t>(cells), seed);
						};
						const float top = at(0, 0) + (at(1, 0) - at(0, 0)) * tx;
						const float low = at(0, 1) + (at(1, 1) - at(0, 1)) * tx;
						sum[static_cast<std::size_t>(y) * kSide + static_cast<std::size_t>(x)] += much * (top + (low - top) * ty);
					}
				}
				++seed;
			}
			std::vector<std::uint32_t> order(count);
			for (std::uint32_t i = 0; i < count; ++i) {
				order[i] = i;
			}
			std::ranges::sort(order, {}, [&](std::uint32_t a_index) { return sum[a_index]; });
			std::vector<std::uint8_t> result(count);
			for (std::size_t i = 0; i < count; ++i) {
				result[order[i]] = static_cast<std::uint8_t>(1 + i * 255 / count);
			}
			return result;
		}();
		return tile;
	}

	// 1..255, a_u and a_v over the texture (wraps round)
	inline std::uint8_t At(float a_u, float a_v)
	{
		const auto cell = [](float a_value) {
			const float turned = a_value * kRepeats;
			return std::min(static_cast<int>((turned - std::floor(turned)) * kSide), kSide - 1);
		};
		return Tile()[static_cast<std::size_t>(cell(a_v)) * kSide + static_cast<std::size_t>(cell(a_u))];
	}

	// what the alpha test lets through when so much is gone (0..1)
	inline std::uint8_t Threshold(float a_gone) { return static_cast<std::uint8_t>(std::clamp(1.0f + a_gone * 254.0f, 1.0f, 255.0f)); }
}
