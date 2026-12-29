#include "Picture.h"

#include "Inflate.h"

namespace Picture
{
	namespace
	{
		using Block = std::array<std::uint32_t, 16>;

		std::uint32_t Pack(int a_r, int a_g, int a_b, int a_a)
		{
			return static_cast<std::uint32_t>(a_r) | static_cast<std::uint32_t>(a_g) << 8 | static_cast<std::uint32_t>(a_b) << 16 | static_cast<std::uint32_t>(a_a) << 24;
		}

		template <class T>
		T Get(const std::uint8_t* a_at)
		{
			T value;
			std::memcpy(&value, a_at, sizeof(T));
			return value;
		}

		// ---- BC1, BC2, BC3

		void Colors(const std::uint8_t* a_at, bool a_punch, Block& a_out)
		{
			const auto                a = Get<std::uint16_t>(a_at);
			const auto                b = Get<std::uint16_t>(a_at + 2);
			std::array<std::array<int, 4>, 4> c{};
			const auto                expand = [](std::uint16_t a_color) {
                return std::array<int, 4>{ (a_color >> 11 & 31) * 255 / 31, (a_color >> 5 & 63) * 255 / 63, (a_color & 31) * 255 / 31, 255 };
			};
			c[0] = expand(a);
			c[1] = expand(b);
			for (std::size_t i = 0; i < 3; ++i) {
				if (a > b || !a_punch) {
					c[2][i] = (2 * c[0][i] + c[1][i]) / 3;
					c[3][i] = (c[0][i] + 2 * c[1][i]) / 3;
				} else {
					c[2][i] = (c[0][i] + c[1][i]) / 2;
				}
			}
			c[2][3] = 255;
			c[3][3] = a > b || !a_punch ? 255 : 0;
			auto bits = Get<std::uint32_t>(a_at + 4);
			for (auto& pixel : a_out) {
				const auto& color = c[bits & 3];
				pixel = Pack(color[0], color[1], color[2], color[3]);
				bits >>= 2;
			}
		}

		void Alpha(const std::uint8_t* a_at, Block& a_out)
		{
			std::array<int, 8> a{ a_at[0], a_at[1] };
			for (int i = 2; i < 8; ++i) {
				if (a[0] > a[1]) {
					a[static_cast<std::size_t>(i)] = ((8 - i) * a[0] + (i - 1) * a[1]) / 7;
				} else {
					a[static_cast<std::size_t>(i)] = i < 6 ? ((6 - i) * a[0] + (i - 1) * a[1]) / 5 : i == 6 ? 0 : 255;
				}
			}
			std::uint64_t bits = Get<std::uint32_t>(a_at + 2) | static_cast<std::uint64_t>(Get<std::uint16_t>(a_at + 6)) << 32;
			for (auto& pixel : a_out) {
				pixel = (pixel & 0x00FFFFFFu) | static_cast<std::uint32_t>(a[bits & 7]) << 24;
				bits >>= 3;
			}
		}

		// ---- BC7

		// which pixel belongs to which part of a block (a bit, two bits a pixel); the pixels whose index is a bit shorter
		constexpr std::array<std::uint16_t, 64> kTwo{ 0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80, 0xE800, 0xFFE8, 0xFF00, 0xFFF0, 0xF000, 0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE, 0x088C, 0x3110, 0x6666, 0x366C, 0x17E8, 0x0FF0, 0x718E, 0x399C, 0xAAAA, 0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696, 0xA55A, 0x73CE, 0x13C8, 0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660, 0x0272, 0x04E4, 0x4E40, 0x2720, 0xC936, 0x936C, 0x39C6, 0x639C, 0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22 };
		constexpr std::array<std::uint32_t, 64> kThree{ 0xAA685050, 0x6A5A5040, 0x5A5A4200, 0x5450A0A8, 0xA5A50000, 0xA0A05050, 0x5555A0A0, 0x5A5A5050, 0xAA550000, 0xAA555500, 0xAAAA5500, 0x90909090, 0x94949494, 0xA4A4A4A4, 0xA9A59450, 0x2A0A4250, 0xA5945040, 0x0A425054, 0xA5A5A500, 0x55A0A0A0, 0xA8A85454, 0x6A6A4040, 0xA4A45000, 0x1A1A0500, 0x0050A4A4, 0xAAA59090, 0x14696914, 0x69691400, 0xA08585A0, 0xAA821414, 0x50A4A450, 0x6A5A0200, 0xA9A58000, 0x5090A0A8, 0xA8A09050, 0x24242424, 0x00AA5500, 0x24924924, 0x24499224, 0x50A50A50, 0x500AA550, 0xAAAA4444, 0x66660000, 0xA5A0A5A0, 0x50A050A0, 0x69286928, 0x44AAAA44, 0x66666600, 0xAA444444, 0x54A854A8, 0x95809580, 0x96969600, 0xA85454A8, 0x80959580, 0xAA141414, 0x96960000, 0xAAAA1414, 0xA05050A0, 0xA0A5A5A0, 0x96000000, 0x40804080, 0xA9A8A9A8, 0xAAAAAA44, 0x2A4A5254 };
		constexpr std::array<std::uint8_t, 64> kTwoSecond{ 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8, 8, 15, 2, 8, 2, 2, 8, 8, 2, 2, 15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6, 6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15, 15, 15, 2, 2, 15 };
		constexpr std::array<std::uint8_t, 64> kThreeSecond{ 3, 3, 15, 15, 8, 3, 15, 15, 8, 8, 6, 6, 6, 5, 3, 3, 3, 3, 8, 15, 3, 3, 6, 10, 5, 8, 8, 6, 8, 5, 15, 15, 8, 15, 3, 5, 6, 10, 8, 15, 15, 3, 15, 5, 15, 15, 15, 15, 3, 15, 5, 5, 5, 8, 5, 10, 5, 10, 8, 13, 15, 12, 3, 3 };
		constexpr std::array<std::uint8_t, 64> kThreeThird{ 15, 8, 8, 3, 15, 15, 3, 8, 15, 15, 15, 15, 15, 15, 15, 8, 15, 8, 15, 3, 15, 8, 15, 8, 3, 15, 6, 10, 15, 15, 10, 8, 15, 3, 15, 10, 10, 8, 9, 10, 6, 15, 8, 15, 3, 6, 6, 8, 15, 3, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3, 15, 15, 8 };

		struct Mode
		{
			int subsets, partition, rotation, selection, color, alpha, ownP, sharedP, index, index2;
		};
		constexpr std::array<Mode, 8> kModes{ { { 3, 4, 0, 0, 4, 0, 1, 0, 3, 0 }, { 2, 6, 0, 0, 6, 0, 0, 1, 3, 0 }, { 3, 6, 0, 0, 5, 0, 0, 0, 2, 0 }, { 2, 6, 0, 0, 7, 0, 1, 0, 2, 0 },
			{ 1, 0, 2, 1, 5, 6, 0, 0, 2, 3 }, { 1, 0, 2, 0, 7, 8, 0, 0, 2, 2 }, { 1, 0, 0, 0, 7, 7, 1, 0, 4, 0 }, { 2, 6, 0, 0, 5, 5, 1, 0, 2, 0 } } };

		int Weight(int a_bits, std::uint32_t a_index)
		{
			static constexpr std::array<int, 4>  two{ 0, 21, 43, 64 };
			static constexpr std::array<int, 8>  three{ 0, 9, 18, 27, 37, 46, 55, 64 };
			static constexpr std::array<int, 16> four{ 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };
			return a_bits == 2 ? two[a_index] : a_bits == 3 ? three[a_index] : four[a_index];
		}

		void Seven(const std::uint8_t* a_at, Block& a_out)
		{
			const std::uint64_t low = Get<std::uint64_t>(a_at);
			const std::uint64_t high = Get<std::uint64_t>(a_at + 8);
			int                 at = 0;
			const auto          bits = [&](int a_count) -> std::uint32_t {
				std::uint32_t value = 0;
				for (int i = 0; i < a_count; ++i, ++at) {
					value |= static_cast<std::uint32_t>((at < 64 ? low >> at : high >> (at - 64)) & 1) << i;
				}
				return value;
			};
			std::size_t number = 0;
			while (number < 8 && !bits(1)) {
				++number;
			}
			if (number == 8) {
				a_out.fill(0);
				return;
			}
			const auto& mode = kModes[number];
			const auto  partition = bits(mode.partition);
			const auto  rotation = bits(mode.rotation);
			const auto  selection = bits(mode.selection);
			const int   ends = mode.subsets * 2;
			std::array<std::array<int, 4>, 6> end{};
			for (std::size_t channel = 0; channel < 3; ++channel) {
				for (int i = 0; i < ends; ++i) {
					end[static_cast<std::size_t>(i)][channel] = static_cast<int>(bits(mode.color));
				}
			}
			for (int i = 0; i < ends; ++i) {
				end[static_cast<std::size_t>(i)][3] = mode.alpha ? static_cast<int>(bits(mode.alpha)) : 255;
			}
			int colorBits = mode.color;
			int alphaBits = mode.alpha;
			if (mode.ownP || mode.sharedP) {
				std::array<int, 6> p{};
				for (int i = 0; i < (mode.ownP ? ends : mode.subsets); ++i) {
					p[static_cast<std::size_t>(i)] = static_cast<int>(bits(1));
				}
				for (int i = 0; i < ends; ++i) {
					const int bit = p[static_cast<std::size_t>(mode.ownP ? i : i / 2)];
					for (std::size_t channel = 0; channel < (mode.alpha ? 4u : 3u); ++channel) {
						auto& value = end[static_cast<std::size_t>(i)][channel];
						value = value << 1 | bit;
					}
				}
				++colorBits;
				alphaBits += mode.alpha ? 1 : 0;
			}
			for (int i = 0; i < ends; ++i) {
				for (std::size_t channel = 0; channel < (mode.alpha ? 4u : 3u); ++channel) {
					const int n = channel < 3 ? colorBits : alphaBits;
					auto&     value = end[static_cast<std::size_t>(i)][channel];
					value <<= 8 - n;
					value |= value >> n;
				}
			}
			const auto subsetOf = [&](std::size_t a_pixel) -> std::size_t {
				return mode.subsets == 1 ? 0u :
				       mode.subsets == 2 ? kTwo[partition] >> a_pixel & 1u :
				                           kThree[partition] >> (a_pixel * 2) & 3u;
			};
			const auto anchor = [&](std::size_t a_pixel) {
				return a_pixel == 0 || (mode.subsets == 2 && a_pixel == kTwoSecond[partition]) ||
				       (mode.subsets == 3 && (a_pixel == kThreeSecond[partition] || a_pixel == kThreeThird[partition]));
			};
			std::array<std::uint32_t, 16> first{}, second{};
			for (std::size_t i = 0; i < 16; ++i) {
				first[i] = bits(mode.index - (anchor(i) ? 1 : 0));
			}
			if (mode.index2) {
				for (std::size_t i = 0; i < 16; ++i) {
					second[i] = bits(mode.index2 - (i == 0 ? 1 : 0));
				}
			}
			for (std::size_t i = 0; i < 16; ++i) {
				const auto subset = subsetOf(i);
				const auto& a = end[subset * 2];
				const auto& b = end[subset * 2 + 1];
				int         color = Weight(mode.index, first[i]);
				int         alpha = mode.index2 ? Weight(mode.index2, second[i]) : color;
				if (selection) {
					std::swap(color, alpha);
				}
				std::array<int, 4> pixel{};
				for (std::size_t channel = 0; channel < 4; ++channel) {
					const int w = channel < 3 ? color : alpha;
					pixel[channel] = ((64 - w) * a[channel] + w * b[channel] + 32) >> 6;
				}
				if (rotation) {
					std::swap(pixel[rotation - 1], pixel[3]);
				}
				a_out[i] = Pack(pixel[0], pixel[1], pixel[2], pixel[3]);
			}
		}

		enum class Kind
		{
			kPlain,       // R, G, B, A
			kPlainBlue,   // B, G, R, A
			kPlainNoAlpha,  // B, G, R, -
			kOne,
			kTwo,
			kThree,
			kSeven
		};
	}

	std::array<float, 4> Image::At(float a_u, float a_v) const
	{
		const float x = a_u * static_cast<float>(width) - 0.5f;
		const float y = a_v * static_cast<float>(height) - 0.5f;
		const float fx = std::floor(x);
		const float fy = std::floor(y);
		const float u = x - fx;
		const float v = y - fy;
		const auto  wrap = [](int a_at, int a_size) { return ((a_at % a_size) + a_size) % a_size; };
		std::array<float, 4> sum{};
		for (int k = 0; k < 4; ++k) {
			const int   px = wrap(static_cast<int>(fx) + (k & 1), width);
			const int   py = wrap(static_cast<int>(fy) + (k >> 1), height);
			const float w = (k & 1 ? u : 1.0f - u) * (k >> 1 ? v : 1.0f - v);
			const auto  pixel = pixels[static_cast<std::size_t>(py) * static_cast<std::size_t>(width) + static_cast<std::size_t>(px)];
			for (std::size_t c = 0; c < 4; ++c) {
				sum[c] += w * static_cast<float>(pixel >> (c * 8) & 255);
			}
		}
		return sum;
	}

	namespace
	{
		std::uint32_t Big(const std::uint8_t* a_at)
		{
			return static_cast<std::uint32_t>(a_at[0]) << 24 | static_cast<std::uint32_t>(a_at[1]) << 16 | static_cast<std::uint32_t>(a_at[2]) << 8 | a_at[3];
		}

		constexpr std::array<std::uint8_t, 8> kPng{ 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };

		Image ReadPng(std::span<const std::uint8_t> a_file)
		{
			std::vector<std::uint8_t>      packed;
			std::array<std::uint32_t, 256> palette;
			palette.fill(0xFF000000u);
			std::array<int, 3> clear{ -1, -1, -1 };  // the color that is see-through (files without alpha)
			Image              image;
			int                depth = 0;
			int                type = 0;
			bool               woven = false;
			for (std::size_t at = 8; at + 12 <= a_file.size();) {
				const std::size_t size = Big(a_file.data() + at);
				const auto        name = Big(a_file.data() + at + 4);
				const auto*       data = a_file.data() + at + 8;
				if (size > a_file.size() - at - 12) {
					throw std::runtime_error("the .png file ends too early");
				}
				if (name == 0x49484452 && size >= 13) {  // IHDR
					if (Big(data) > 16384 || Big(data + 4) > 16384) {
						throw std::runtime_error("a .png file of a strange size");
					}
					image.width = static_cast<int>(Big(data));
					image.height = static_cast<int>(Big(data + 4));
					depth = data[8];
					type = data[9];
					woven = data[12] != 0;
				} else if (name == 0x504C5445) {  // PLTE
					for (std::size_t i = 0; i < std::min<std::size_t>(size / 3, 256); ++i) {
						palette[i] = Pack(data[i * 3], data[i * 3 + 1], data[i * 3 + 2], 255);
					}
				} else if (name == 0x74524E53) {  // tRNS
					if (type == 3) {
						for (std::size_t i = 0; i < std::min<std::size_t>(size, 256); ++i) {
							palette[i] = (palette[i] & 0x00FFFFFFu) | static_cast<std::uint32_t>(data[i]) << 24;
						}
					} else {
						for (std::size_t i = 0; i < 3 && i * 2 + 1 < size; ++i) {
							clear[i] = data[i * 2] << 8 | data[i * 2 + 1];
						}
					}
				} else if (name == 0x49444154) {  // IDAT
					packed.insert(packed.end(), data, data + size);
				} else if (name == 0x49454E44) {  // IEND
					break;
				}
				at += size + 12;
			}
			const int  channels = type == 0 || type == 3 ? 1 : type == 4 ? 2 : type == 2 ? 3 : type == 6 ? 4 : 0;
			const bool depthRight = depth == 8 || (depth == 16 && type != 3) || ((depth == 1 || depth == 2 || depth == 4) && channels == 1);
			if (image.width < 1 || image.height < 1 || !channels || !depthRight) {
				throw std::runtime_error("a .png file that can't be read");
			}
			struct Pass
			{
				int x, y, stepX, stepY;
			};
			static constexpr std::array<Pass, 7> kWoven{ { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 } } };
			static constexpr std::array<Pass, 1> kWhole{ { { 0, 0, 1, 1 } } };
			const auto  passes = woven ? std::span<const Pass>(kWoven) : std::span<const Pass>(kWhole);
			const auto  wide = [&](const Pass& a_pass) { return (image.width - a_pass.x + a_pass.stepX - 1) / a_pass.stepX; };
			const auto  high = [&](const Pass& a_pass) { return (image.height - a_pass.y + a_pass.stepY - 1) / a_pass.stepY; };
			const auto  line = [&](int a_width) { return (static_cast<std::size_t>(a_width) * static_cast<std::size_t>(channels * depth) + 7) / 8; };
			std::size_t whole = 0;
			for (const auto& pass : passes) {
				whole += wide(pass) > 0 && high(pass) > 0 ? (line(wide(pass)) + 1) * static_cast<std::size_t>(high(pass)) : 0;
			}
			auto raw = Inflate::Zlib(packed, whole);
			if (raw.size() < whole) {
				throw std::runtime_error("the .png file ends too early");
			}
			image.pixels.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height));
			const std::size_t back = static_cast<std::size_t>(std::max(1, channels * depth / 8));
			auto*             row = raw.data();
			for (const auto& pass : passes) {
				const int w = wide(pass);
				const int h = high(pass);
				if (w <= 0 || h <= 0) {
					continue;
				}
				const std::size_t         bytes = line(w);
				std::vector<std::uint8_t> before(bytes, 0);
				for (int y = 0; y < h; ++y, row += bytes + 1) {
					auto* now = row + 1;
					if (row[0] > 4) {
						throw std::runtime_error("broken lines in the .png file");
					}
					for (std::size_t i = 0; i < bytes; ++i) {
						const int a = i >= back ? now[i - back] : 0;
						const int b = before[i];
						const int c = i >= back ? before[i - back] : 0;
						const int pa = std::abs(b - c);
						const int pb = std::abs(a - c);
						const int pc = std::abs(a + b - 2 * c);
						const int add = row[0] == 1 ? a : row[0] == 2 ? b : row[0] == 3 ? (a + b) / 2 : row[0] == 4 ? (pa <= pb && pa <= pc ? a : pb <= pc ? b : c) : 0;
						now[i] = static_cast<std::uint8_t>(now[i] + add);
					}
					std::memcpy(before.data(), now, bytes);
					const auto value = [&](int a_x, int a_channel) -> int {
						const auto i = static_cast<std::size_t>(a_x * channels + a_channel);
						if (depth == 16) {
							return now[i * 2] << 8 | now[i * 2 + 1];
						}
						const auto bit = i * static_cast<std::size_t>(depth);
						return depth == 8 ? now[i] : now[bit / 8] >> (8 - depth - static_cast<int>(bit % 8)) & ((1 << depth) - 1);
					};
					const int most = (1 << depth) - 1;
					for (int x = 0; x < w; ++x) {
						const auto    byte = [&](int a_channel) { return value(x, a_channel) * 255 / most; };
						std::uint32_t color;
						if (type == 3) {
							color = palette[static_cast<std::size_t>(value(x, 0))];
						} else if (channels < 3) {
							const int gray = byte(0);
							color = Pack(gray, gray, gray, channels == 2 ? byte(1) : value(x, 0) == clear[0] ? 0 : 255);
						} else {
							const bool gone = channels == 3 && value(x, 0) == clear[0] && value(x, 1) == clear[1] && value(x, 2) == clear[2];
							color = Pack(byte(0), byte(1), byte(2), channels == 4 ? byte(3) : gone ? 0 : 255);
						}
						image.pixels[static_cast<std::size_t>(pass.y + y * pass.stepY) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(pass.x + x * pass.stepX)] = color;
					}
				}
			}
			return image;
		}
	}

	Image Read(std::span<const std::uint8_t> a_file, int a_width)
	{
		if (a_file.size() > 8 && std::equal(kPng.begin(), kPng.end(), a_file.begin())) {
			return ReadPng(a_file);
		}
		if (a_file.size() < 128 || Get<std::uint32_t>(a_file.data()) != 0x20534444) {
			throw std::runtime_error("not a .dds or .png file");
		}
		const auto  field = [&](std::size_t a_index) { return Get<std::uint32_t>(a_file.data() + 4 + a_index * 4); };
		int         height = static_cast<int>(field(2));
		int         width = static_cast<int>(field(3));
		const int   mips = std::max(1, static_cast<int>(field(6)));
		const auto  flags = field(19);
		const auto  code = field(20);
		std::size_t at = 128;
		Image       image;
		Kind        kind;
		if ((flags & 4) && code == 0x30315844) {  // "DX10"
			if (a_file.size() < 148) {
				throw std::runtime_error("the .dds file ends too early");
			}
			const auto format = Get<std::uint32_t>(a_file.data() + 128);
			at = 148;
			switch (format) {
			case 27: case 28: case 29: kind = Kind::kPlain; break;
			case 87: case 90: case 91: kind = Kind::kPlainBlue; break;
			case 88: case 92: case 93: kind = Kind::kPlainNoAlpha; break;
			case 70: case 71: case 72: kind = Kind::kOne; break;
			case 73: case 74: case 75: kind = Kind::kTwo; break;
			case 76: case 77: case 78: kind = Kind::kThree; break;
			case 97: case 98: case 99: kind = Kind::kSeven; break;
			default: throw std::runtime_error(std::format("a .dds format that can't be read (DXGI {})", format));
			}
			image.srgb = format == 29 || format == 91 || format == 93 || format == 72 || format == 75 || format == 78 || format == 99;
		} else if (flags & 4) {
			switch (code) {
			case 0x31545844: kind = Kind::kOne; break;                      // DXT1
			case 0x32545844: case 0x33545844: kind = Kind::kTwo; break;     // DXT2, DXT3
			case 0x34545844: case 0x35545844: kind = Kind::kThree; break;   // DXT4, DXT5
			default: throw std::runtime_error(std::format("a .dds format that can't be read (code {:08X})", code));
			}
		} else if ((flags & 0x40) && field(21) == 32) {
			kind = field(22) == 0xFF ? Kind::kPlain : flags & 1 ? Kind::kPlainBlue : Kind::kPlainNoAlpha;
		} else {
			throw std::runtime_error("a .dds format that can't be read");
		}
		if (width < 1 || height < 1 || width > 16384 || height > 16384) {
			throw std::runtime_error("a .dds file of a strange size");
		}
		const bool blocks = kind >= Kind::kOne;
		const auto size = [&](int a_w, int a_h) {
			return blocks ? static_cast<std::size_t>((a_w + 3) / 4) * static_cast<std::size_t>((a_h + 3) / 4) * (kind == Kind::kOne ? 8u : 16u) :
			                static_cast<std::size_t>(a_w) * static_cast<std::size_t>(a_h) * 4u;
		};
		for (int mip = 1; mip < mips && width / 2 >= a_width && height > 1; ++mip) {
			at += size(width, height);
			width /= 2;
			height /= 2;
		}
		if (at + size(width, height) > a_file.size()) {
			throw std::runtime_error("the .dds file ends too early");
		}
		image.width = width;
		image.height = height;
		image.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
		const auto* from = a_file.data() + at;
		if (!blocks) {
			std::memcpy(image.pixels.data(), from, image.pixels.size() * 4);
			if (kind != Kind::kPlain) {
				for (auto& pixel : image.pixels) {
					pixel = (pixel & 0xFF00FF00u) | (pixel >> 16 & 0xFF) | (pixel & 0xFF) << 16;
					pixel |= kind == Kind::kPlainNoAlpha ? 0xFF000000u : 0u;
				}
			}
			return image;
		}
		Block block{};
		for (int y = 0; y < height; y += 4) {
			for (int x = 0; x < width; x += 4) {
				switch (kind) {
				case Kind::kOne:
					Colors(from, true, block);
					from += 8;
					break;
				case Kind::kTwo:
					Colors(from + 8, false, block);
					for (std::size_t i = 0; i < 16; ++i) {
						const std::uint32_t alpha = (Get<std::uint64_t>(from) >> (i * 4) & 15) * 17u;
						block[i] = (block[i] & 0x00FFFFFFu) | alpha << 24;
					}
					from += 16;
					break;
				case Kind::kThree:
					Colors(from + 8, false, block);
					Alpha(from, block);
					from += 16;
					break;
				default:
					Seven(from, block);
					from += 16;
					break;
				}
				for (int by = 0; by < 4 && y + by < height; ++by) {
					for (int bx = 0; bx < 4 && x + bx < width; ++bx) {
						image.pixels[static_cast<std::size_t>(y + by) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x + bx)] = block[static_cast<std::size_t>(by * 4 + bx)];
					}
				}
			}
		}
		return image;
	}
}
