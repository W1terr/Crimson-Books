#pragma once

// A .dds or .png file read into plain pixels: the paper of a page, the pictures in books and on treasure maps, key icons.
namespace Picture
{
	struct Image
	{
		int                        width{ 0 };
		int                        height{ 0 };
		bool                       srgb{ false };  // the file says its colors are sRGB
		std::vector<std::uint32_t> pixels;         // R, G, B, A from the low byte

		// between the pixels, a_u and a_v 0..1 over the image; wraps round
		std::array<float, 4> At(float a_u, float a_v) const;
	};

	// The file's smallest mip level that is still a_width wide or wider (the full one, if none is). Block compressed (BC1 to
	// BC3, BC7) and plain 32 bit .dds files, every .png (in full); throws std::runtime_error for others.
	Image Read(std::span<const std::uint8_t> a_file, int a_width);
}
