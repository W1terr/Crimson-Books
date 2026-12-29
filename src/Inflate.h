#pragma once

// zlib streams unpacked (compressed .swf files: the game's fonts). RFC 1950 / 1951.
namespace Inflate
{
	// a_size: how much comes out (throws std::runtime_error on broken data)
	std::vector<std::uint8_t> Zlib(std::span<const std::uint8_t> a_data, std::size_t a_size);
}
