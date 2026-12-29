#include "Inflate.h"

namespace Inflate
{
	namespace
	{
		struct Bits
		{
			std::span<const std::uint8_t> data;
			std::size_t                   at{ 0 };
			std::uint32_t                 hold{ 0 };
			int                           count{ 0 };

			std::uint32_t Get(int a_bits)
			{
				while (count < a_bits) {
					if (at >= data.size()) {
						throw std::runtime_error("the compressed data ends too early");
					}
					hold |= static_cast<std::uint32_t>(data[at++]) << count;
					count += 8;
				}
				const std::uint32_t value = hold & ((1u << a_bits) - 1u);
				hold >>= a_bits;
				count -= a_bits;
				return value;
			}
		};

		// canonical codes: how many of each length, the symbols in order
		struct Codes
		{
			std::array<std::uint16_t, 16>  count{};
			std::array<std::uint16_t, 288> symbol{};

			void Build(std::span<const std::uint8_t> a_lengths)
			{
				count = {};
				for (const auto length : a_lengths) {
					++count[length];
				}
				count[0] = 0;
				std::array<std::uint16_t, 16> offset{};
				for (std::size_t i = 1; i < 15; ++i) {
					offset[i + 1] = static_cast<std::uint16_t>(offset[i] + count[i]);
				}
				for (std::size_t i = 0; i < a_lengths.size(); ++i) {
					if (a_lengths[i]) {
						symbol[offset[a_lengths[i]]++] = static_cast<std::uint16_t>(i);
					}
				}
			}

			int Decode(Bits& a_bits) const
			{
				int code = 0;
				int first = 0;
				int index = 0;
				for (std::size_t length = 1; length < 16; ++length) {
					code |= static_cast<int>(a_bits.Get(1));
					const int n = count[length];
					if (code - n < first) {
						return symbol[static_cast<std::size_t>(index + code - first)];
					}
					index += n;
					first = (first + n) << 1;
					code <<= 1;
				}
				throw std::runtime_error("a broken code in the compressed data");
			}
		};

		void Block(Bits& a_bits, const Codes& a_letters, const Codes& a_distances, std::vector<std::uint8_t>& a_out, std::size_t a_size)
		{
			static constexpr std::array<std::uint16_t, 29> kLength{ 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
			static constexpr std::array<std::uint8_t, 29>  kLengthBits{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
			static constexpr std::array<std::uint16_t, 30> kDistance{ 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
			static constexpr std::array<std::uint8_t, 30>  kDistanceBits{ 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
			for (;;) {
				const int symbol = a_letters.Decode(a_bits);
				if (symbol == 256) {
					return;
				}
				if (symbol < 256) {
					a_out.push_back(static_cast<std::uint8_t>(symbol));
				} else {
					const auto i = static_cast<std::size_t>(symbol - 257);
					if (i >= kLength.size()) {
						throw std::runtime_error("a broken length in the compressed data");
					}
					const std::size_t length = kLength[i] + a_bits.Get(kLengthBits[i]);
					const auto        d = static_cast<std::size_t>(a_distances.Decode(a_bits));
					if (d >= kDistance.size()) {
						throw std::runtime_error("a broken distance in the compressed data");
					}
					const std::size_t distance = kDistance[d] + a_bits.Get(kDistanceBits[d]);
					if (distance > a_out.size()) {
						throw std::runtime_error("a broken distance in the compressed data");
					}
					for (std::size_t k = 0; k < length; ++k) {
						a_out.push_back(a_out[a_out.size() - distance]);
					}
				}
				if (a_out.size() > a_size + 1024) {
					throw std::runtime_error("more data than the file says");
				}
			}
		}
	}

	std::vector<std::uint8_t> Zlib(std::span<const std::uint8_t> a_data, std::size_t a_size)
	{
		if (a_data.size() < 6 || (a_data[0] & 0x0F) != 8 || a_size > (256u << 20)) {
			throw std::runtime_error("not zlib data");
		}
		std::vector<std::uint8_t> out;
		out.reserve(a_size + 1024);
		Bits bits{ a_data, 2 };
		for (bool last = false; !last;) {
			last = bits.Get(1) != 0;
			const auto kind = bits.Get(2);
			if (kind == 0) {
				bits.hold = 0;
				bits.count = 0;
				if (bits.at + 4 > a_data.size()) {
					throw std::runtime_error("the compressed data ends too early");
				}
				const std::size_t length = a_data[bits.at] | static_cast<std::size_t>(a_data[bits.at + 1]) << 8;
				bits.at += 4;
				if (bits.at + length > a_data.size() || out.size() + length > a_size + 1024) {
					throw std::runtime_error("the compressed data ends too early");
				}
				out.insert(out.end(), a_data.begin() + static_cast<std::ptrdiff_t>(bits.at), a_data.begin() + static_cast<std::ptrdiff_t>(bits.at + length));
				bits.at += length;
				continue;
			}
			std::array<std::uint8_t, 320> lengths{};
			Codes                         letters, distances;
			if (kind == 1) {
				for (std::size_t i = 0; i < 288; ++i) {
					lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
				}
				letters.Build(std::span(lengths).first(288));
				lengths.fill(5);
				distances.Build(std::span(lengths).first(30));
			} else if (kind == 2) {
				static constexpr std::array<std::uint8_t, 19> kOrder{ 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
				const std::size_t                             nLetters = bits.Get(5) + 257;
				const std::size_t                             nDistances = bits.Get(5) + 1;
				const std::size_t                             nCodes = bits.Get(4) + 4;
				if (nLetters > 286 || nDistances > 30) {
					throw std::runtime_error("broken codes in the compressed data");
				}
				for (std::size_t i = 0; i < nCodes; ++i) {
					lengths[kOrder[i]] = static_cast<std::uint8_t>(bits.Get(3));
				}
				Codes codes;
				codes.Build(std::span(lengths).first(19));
				lengths = {};
				for (std::size_t i = 0; i < nLetters + nDistances;) {
					const int symbol = codes.Decode(bits);
					if (symbol < 16) {
						lengths[i++] = static_cast<std::uint8_t>(symbol);
						continue;
					}
					std::uint8_t value = 0;
					std::size_t  repeat = 0;
					if (symbol == 16) {
						if (i == 0) {
							throw std::runtime_error("broken codes in the compressed data");
						}
						value = lengths[i - 1];
						repeat = 3 + bits.Get(2);
					} else {
						repeat = symbol == 17 ? 3 + bits.Get(3) : 11 + bits.Get(7);
					}
					if (i + repeat > nLetters + nDistances) {
						throw std::runtime_error("broken codes in the compressed data");
					}
					while (repeat--) {
						lengths[i++] = value;
					}
				}
				letters.Build(std::span(lengths).first(nLetters));
				distances.Build(std::span(lengths).subspan(nLetters, nDistances));
			} else {
				throw std::runtime_error("a broken block in the compressed data");
			}
			Block(bits, letters, distances, out, a_size);
		}
		return out;
	}
}
