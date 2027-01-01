#include "Typeset.h"

#include "Inflate.h"

namespace Typeset
{
	namespace
	{
		std::string Lower(std::string_view a_text)
		{
			std::string text(a_text);
			std::ranges::transform(text, text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
			return text;
		}

		template <class T>
		T Get(const File& a_file, std::size_t a_at)
		{
			if (a_at + sizeof(T) > a_file.size()) {
				throw std::runtime_error("the file ends too early");
			}
			T value;
			std::memcpy(&value, a_file.data() + a_at, sizeof(T));
			return value;
		}

		// ---- the shapes of a .swf

		struct Bits
		{
			const File& file;
			std::size_t at;  // in bits

			std::uint32_t Get(int a_count)
			{
				std::uint32_t value = 0;
				for (int i = 0; i < a_count; ++i, ++at) {
					if (at / 8 >= file.size()) {
						throw std::runtime_error("a glyph ends too early");
					}
					value = value << 1 | (file[at / 8] >> (7 - at % 8) & 1u);
				}
				return value;
			}

			int Signed(int a_count)
			{
				if (a_count == 0) {
					return 0;
				}
				const auto value = Get(a_count);
				return value & 1u << (a_count - 1) ? static_cast<int>(value | ~((1u << (a_count - 1) << 1) - 1u)) : static_cast<int>(value);
			}
		};

		void ReadShape(const File& a_file, std::size_t a_at, float a_unit, Glyph& a_glyph)
		{
			Bits       bits{ a_file, a_at * 8 };
			const int  fillBits = static_cast<int>(bits.Get(4));
			const int  lineBits = static_cast<int>(bits.Get(4));
			int        x = 0;
			int        y = 0;
			bool       fill0 = false;
			bool       fill1 = false;
			const auto point = [&](float a_x, float a_y) { return Point{ a_x / a_unit, a_y / a_unit }; };
			const auto edge = [&](Point a_from, Point a_to) {
				if (fill0 != fill1) {
					a_glyph.edges.push_back(fill1 ? std::array{ a_from, a_to } : std::array{ a_to, a_from });
				}
			};
			for (int records = 0; records < 20000; ++records) {
				if (bits.Get(1) == 0) {
					const auto flags = bits.Get(5);
					if (flags == 0) {
						return;
					}
					if (flags & 1) {
						const int n = static_cast<int>(bits.Get(5));
						x = bits.Signed(n);
						y = bits.Signed(n);
					}
					if (flags & 2) {
						fill0 = bits.Get(fillBits) != 0;
					}
					if (flags & 4) {
						fill1 = bits.Get(fillBits) != 0;
					}
					if (flags & 8) {
						bits.Get(lineBits);
					}
					if (flags & 16) {
						return;  // (new styles: not in fonts)
					}
					continue;
				}
				const bool straight = bits.Get(1) != 0;
				const int  n = static_cast<int>(bits.Get(4)) + 2;
				const auto from = point(static_cast<float>(x), static_cast<float>(y));
				if (straight) {
					if (bits.Get(1)) {
						x += bits.Signed(n);
						y += bits.Signed(n);
					} else if (bits.Get(1)) {
						y += bits.Signed(n);
					} else {
						x += bits.Signed(n);
					}
					edge(from, point(static_cast<float>(x), static_cast<float>(y)));
					continue;
				}
				x += bits.Signed(n);
				y += bits.Signed(n);
				const auto bend = point(static_cast<float>(x), static_cast<float>(y));
				x += bits.Signed(n);
				y += bits.Signed(n);
				const auto  to = point(static_cast<float>(x), static_cast<float>(y));
				const float away = std::hypot(from.x - 2.0f * bend.x + to.x, from.y - 2.0f * bend.y + to.y) * 0.25f;
				const int   steps = std::clamp(static_cast<int>(std::ceil(std::sqrt(away / 0.001f))), 1, 24);
				auto        last = from;
				for (int i = 1; i <= steps; ++i) {
					const float t = static_cast<float>(i) / static_cast<float>(steps);
					const float s = 1.0f - t;
					const auto  next = i == steps ? to : Point{ s * s * from.x + 2.0f * s * t * bend.x + t * t * to.x, s * s * from.y + 2.0f * s * t * bend.y + t * t * to.y };
					edge(last, next);
					last = next;
				}
			}
		}

		// ---- drawing

		void Blend(std::uint32_t& a_pixel, std::uint32_t a_color, float a_cover, bool a_paper)
		{
			const float alpha = a_cover * static_cast<float>(a_color >> 24) / 255.0f;
			if (alpha <= 0.002f) {
				return;
			}
			const float under = a_paper ? 1.0f : static_cast<float>(a_pixel >> 24) / 255.0f;
			const float whole = alpha + under * (1.0f - alpha);
			std::uint32_t out = a_paper ? std::max(a_pixel >> 24, static_cast<std::uint32_t>(alpha * 255.0f + 0.5f)) << 24 : static_cast<std::uint32_t>(whole * 255.0f + 0.5f) << 24;
			for (int shift = 0; shift < 24; shift += 8) {
				const auto  a = static_cast<float>(a_color >> shift & 255);
				const auto  b = static_cast<float>(a_pixel >> shift & 255);
				const float mixed = (a * alpha + b * under * (1.0f - alpha)) / whole;
				out |= static_cast<std::uint32_t>(std::clamp(mixed + 0.5f, 0.0f, 255.0f)) << shift;
			}
			a_pixel = out;
		}

		// how much of each pixel an outline covers: the areas right of its edges summed up
		struct Cover
		{
			int                width{ 0 };
			int                height{ 0 };
			std::vector<float> sums;

			void Line(Point a_from, Point a_to)
			{
				if (a_from.y == a_to.y) {
					return;
				}
				const float direction = a_from.y < a_to.y ? 1.0f : -1.0f;
				if (direction < 0.0f) {
					std::swap(a_from, a_to);
				}
				const float slope = (a_to.x - a_from.x) / (a_to.y - a_from.y);
				float       x = a_from.x;
				if (a_from.y < 0.0f) {
					x -= a_from.y * slope;
				}
				const int first = std::max(0, static_cast<int>(a_from.y));
				const int last = std::min(height, static_cast<int>(std::ceil(a_to.y)));
				for (int row = first; row < last; ++row) {
					auto*       line = sums.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(width + 2);
					const float dy = std::min(static_cast<float>(row + 1), a_to.y) - std::max(static_cast<float>(row), a_from.y);
					const float next = x + slope * dy;
					const float d = dy * direction;
					const float x0 = std::clamp(std::min(x, next), 0.0f, static_cast<float>(width));
					const float x1 = std::clamp(std::max(x, next), 0.0f, static_cast<float>(width));
					const float x0Floor = std::floor(x0);
					const int   x0i = static_cast<int>(x0Floor);
					const float x1Ceil = std::ceil(x1);
					const int   x1i = static_cast<int>(x1Ceil);
					if (x1i <= x0i + 1) {
						const float middle = 0.5f * (x0 + x1) - x0Floor;
						line[x0i] += d - d * middle;
						line[x0i + 1] += d * middle;
					} else {
						const float s = 1.0f / (x1 - x0);
						const float x0f = x0 - x0Floor;
						const float a0 = 0.5f * s * (1.0f - x0f) * (1.0f - x0f);
						const float x1f = x1 - x1Ceil + 1.0f;
						const float am = 0.5f * s * x1f * x1f;
						line[x0i] += d * a0;
						if (x1i == x0i + 2) {
							line[x0i + 1] += d * (1.0f - a0 - am);
						} else {
							const float a1 = s * (1.5f - x0f);
							line[x0i + 1] += d * (a1 - a0);
							for (int xi = x0i + 2; xi < x1i - 1; ++xi) {
								line[xi] += d * s;
							}
							const float a2 = a1 + static_cast<float>(x1i - x0i - 3) * s;
							line[x1i - 1] += d * (1.0f - a2 - am);
						}
						line[x1i] += d * am;
					}
					x = next;
				}
			}
		};

		// ---- the text

		struct Style
		{
			const Font*   font{ nullptr };
			float         size{ 22.0f };
			std::uint32_t color{ 0xFF000000 };
			bool          bold{ false };
			bool          italic{ false };
			bool          underline{ false };
		};

		enum class Align
		{
			kLeft,
			kCenter,
			kRight,
			kJustify
		};

		struct Item
		{
			char32_t    code{ 0 };  // 0: a picture
			std::size_t style{ 0 };
			std::size_t plate{ 0 };
		};

		struct Paragraph
		{
			std::vector<Item> items;
			Align             align{ Align::kLeft };
			std::size_t       style{ 0 };  // an empty one's
		};

		struct Text
		{
			std::vector<Paragraph>   paragraphs{ 1 };
			std::vector<Style>       styles;
			std::vector<Page::Plate> plates;
		};

		bool Space(char32_t a_code) { return a_code == U' ' || a_code == U'\t' || a_code == 0xA0 || a_code == 0x3000; }

		std::string Narrow(std::u32string_view a_text)
		{
			std::string text;
			for (const auto c : a_text) {
				text += c < 0x80 ? static_cast<char>(c) : '?';
			}
			return text;
		}

		std::string Attribute(std::u32string_view a_tag, std::string_view a_name)
		{
			const auto tag = Narrow(a_tag);
			const auto lower = Lower(tag);
			for (std::size_t at = 0; (at = lower.find(a_name, at)) != std::string::npos; ++at) {
				if (at == 0 || (lower[at - 1] != ' ' && lower[at - 1] != '\t' && lower[at - 1] != '\'' && lower[at - 1] != '"' && lower[at - 1] != '\n')) {
					continue;
				}
				auto from = lower.find_first_not_of(" \t", at + a_name.size());
				if (from == std::string::npos || lower[from] != '=') {
					continue;
				}
				from = lower.find_first_not_of(" \t", from + 1);
				if (from == std::string::npos) {
					return {};
				}
				if (tag[from] == '\'' || tag[from] == '"') {
					const auto to = tag.find(tag[from], from + 1);
					return tag.substr(from + 1, to == std::string::npos ? std::string::npos : to - from - 1);
				}
				const auto to = tag.find_first_of(" \t/>", from);
				return tag.substr(from, to == std::string::npos ? std::string::npos : to - from);
			}
			return {};
		}

		float Number(const std::string& a_text, float a_else)
		{
			float      value = a_else;
			const auto from = a_text.find_first_of("0123456789.");
			if (from != std::string::npos) {
				std::from_chars(a_text.data() + from, a_text.data() + a_text.size(), value);
			}
			return value;
		}

		Text Parse(std::u32string_view a_text, const Setting& a_setting, const Fonts& a_fonts, const LoadImage& a_load)
		{
			Text text;
			text.styles.push_back({ a_fonts.Find(a_setting.font), a_setting.size, a_setting.color });
			std::vector<Style> opened;  // <font> inside <font>
			Style              style = text.styles.front();
			Align              align = Align::kLeft;
			const auto         use = [&]() {
                const auto& last = text.styles.back();
                if (last.font != style.font || last.size != style.size || last.color != style.color || last.bold != style.bold || last.italic != style.italic || last.underline != style.underline) {
                    text.styles.push_back(style);
                }
                if (text.paragraphs.back().items.empty()) {
                    text.paragraphs.back().style = text.styles.size() - 1;
                }
                return text.styles.size() - 1;
			};
			const auto breakLine = [&]() {
				text.paragraphs.emplace_back();
				text.paragraphs.back().align = align;
				text.paragraphs.back().style = use();
			};
			const auto add = [&](char32_t a_code) { text.paragraphs.back().items.push_back({ a_code, use(), 0 }); };
			for (std::size_t i = 0; i < a_text.size(); ++i) {
				const auto c = a_text[i];
				if (c == U'\r' || c == U'\n') {
					if (c == U'\r' && i + 1 < a_text.size() && a_text[i + 1] == U'\n') {
						++i;
					}
					breakLine();
					continue;
				}
				if (c == U'&') {
					const auto to = a_text.find(U';', i);
					if (to != std::u32string_view::npos && to - i <= 9) {
						const auto name = Lower(Narrow(a_text.substr(i + 1, to - i - 1)));
						char32_t   code = name == "amp" ? U'&' : name == "lt" ? U'<' : name == "gt" ? U'>' : name == "quot" ? U'"' : name == "apos" ? U'\'' : name == "nbsp" ? 0xA0 : 0;
						if (!code && name.size() > 1 && name[0] == '#') {
							std::uint32_t value = 0;
							const bool    hex = name[1] == 'x';
							std::from_chars(name.data() + (hex ? 2 : 1), name.data() + name.size(), value, hex ? 16 : 10);
							code = value;
						}
						if (code) {
							add(code);
							i = to;
							continue;
						}
					}
				}
				const auto end = c == U'<' ? a_text.find(U'>', i) : std::u32string_view::npos;
				if (end == std::u32string_view::npos) {
					add(c);
					continue;
				}
				const auto tag = a_text.substr(i + 1, end - i - 1);
				i = end;
				auto       word = Lower(Narrow(tag.substr(0, tag.find_first_of(U" \t\r\n="))));
				const bool closes = word.starts_with('/');
				if (closes) {
					word.erase(0, 1);
				} else if (word.ends_with('/')) {
					word.pop_back();
				}
				if (word == "font") {
					if (closes) {
						if (!opened.empty()) {
							const auto& before = opened.back();
							style.font = before.font;
							style.size = before.size;
							style.color = before.color;
							opened.pop_back();
						}
					} else {
						opened.push_back(style);
						if (const auto face = Attribute(tag, "face"); !face.empty()) {
							style.font = a_fonts.Find(face, style.bold);
						}
						if (const auto size = Attribute(tag, "size"); !size.empty()) {
							const float value = Number(size, style.size);
							style.size = std::clamp(size[0] == '+' ? style.size + value : size[0] == '-' ? style.size - value : value, 4.0f, 200.0f);
						}
						if (const auto color = Attribute(tag, "color"); color.starts_with('#')) {
							std::uint32_t value = 0;
							std::from_chars(color.data() + 1, color.data() + color.size(), value, 16);
							style.color = 0xFF000000 | (value & 0xFF) << 16 | (value & 0xFF00) | (value >> 16 & 0xFF);
						}
						// (its alpha: the unreadable parts of some books)
						if (const auto alpha = Attribute(tag, "alpha"); !alpha.empty()) {
							const float value = std::clamp(Number(alpha, 100.0f), 0.0f, 100.0f);
							style.color = (style.color & 0x00FFFFFF) | static_cast<std::uint32_t>(value * 2.55f + 0.5f) << 24;
						}
					}
					use();
				} else if (word == "b") {
					style.bold = !closes;
				} else if (word == "i") {
					style.italic = !closes;
				} else if (word == "u") {
					style.underline = !closes;
				} else if (word == "br" || word == "sbr") {
					breakLine();
				} else if (word == "li") {
					if (!text.paragraphs.back().items.empty()) {
						breakLine();
					}
					if (!closes) {
						add(0x2022);
						add(U' ');
					}
				} else if (word == "p") {
					if (!text.paragraphs.back().items.empty()) {
						breakLine();
					}
					align = Align::kLeft;
					if (!closes) {
						const auto to = Lower(Attribute(tag, "align"));
						align = to == "center" ? Align::kCenter : to == "right" ? Align::kRight : to == "justify" ? Align::kJustify : Align::kLeft;
					}
					text.paragraphs.back().align = align;
				} else if (word == "img" && !closes) {
					auto path = Attribute(tag, "src");
					if (Lower(path).starts_with("img://")) {
						path.erase(0, 6);
					}
					Page::Plate plate;
					plate.image = a_load ? a_load(path) : nullptr;
					plate.width = Number(Attribute(tag, "width"), plate.image ? static_cast<float>(plate.image->width) : 0.0f);
					plate.height = Number(Attribute(tag, "height"), plate.image ? static_cast<float>(plate.image->height) : 0.0f);
					if (plate.width > 0.0f && plate.height > 0.0f) {
						text.plates.push_back(std::move(plate));
						text.paragraphs.back().items.push_back({ 0, use(), text.plates.size() - 1 });
					}
				}
			}
			return text;
		}

		// ---- where a line may end

		// languages without spaces: the line ends behind any letter
		bool Wide(char32_t a_code) { return (a_code >= 0x2E80 && a_code < 0xFB00) || (a_code >= 0xFF00 && a_code < 0xFFF0); }

		// ... but no line starts with one of these, or ends with one of those
		bool Closing(char32_t a_code)
		{
			static constexpr std::u32string_view kSigns = U"!),.:;?]}\u2019\u201D\u2025\u2026\u3001\u3002\u3005\u3009\u300B\u300D\u300F\u3011\u3015\u3017"
														  U"\u3041\u3043\u3045\u3047\u3049\u3063\u3083\u3085\u3087\u308E\u309B\u309C\u309D\u309E"
														  U"\u30A1\u30A3\u30A5\u30A7\u30A9\u30C3\u30E3\u30E5\u30E7\u30EE\u30F5\u30F6\u30FB\u30FC\u30FD\u30FE"
														  U"\uFF01\uFF09\uFF0C\uFF0E\uFF1A\uFF1B\uFF1F\uFF3D\uFF5D\uFF61\uFF63\uFF64\uFF70"sv;
			return kSigns.contains(a_code);
		}
		bool Opening(char32_t a_code)
		{
			static constexpr std::u32string_view kSigns = U"([{\u2018\u201C\u3008\u300A\u300C\u300E\u3010\u3014\u3016\uFF08\uFF3B\uFF5B\uFF62"sv;
			return kSigns.contains(a_code);
		}

		// (0: a picture)
		bool MayBreak(char32_t a_before, char32_t a_after)
		{
			if (!a_before || !a_after || (Space(a_before) && a_before != 0xA0) || a_before == U'-' || a_before == 0x2013 || a_before == 0x2014) {
				return true;
			}
			return (Wide(a_before) || Wide(a_after)) && !Closing(a_after) && !Opening(a_before);
		}

		bool PageBreak(const Paragraph& a_paragraph)
		{
			std::string line;
			for (const auto& item : a_paragraph.items) {
				if (!item.code) {
					return false;
				}
				if (!Space(item.code)) {
					line += item.code < 0x80 ? static_cast<char>(item.code) : '?';
				}
			}
			return Lower(line) == "[pagebreak]";
		}
	}

	void Canvas::Make(int a_width, int a_height, std::uint32_t a_color)
	{
		width = a_width;
		height = a_height;
		pixels.assign(static_cast<std::size_t>(a_width) * static_cast<std::size_t>(a_height), a_color);
	}

	// ---- fonts

	const Glyph* Font::Find(char32_t a_code) const
	{
		if (read) {
			const auto [at, fresh] = letters.try_emplace(a_code);
			if (Glyph glyph; fresh && read(a_code, glyph)) {
				at->second = std::move(glyph);
			}
			return at->second ? &*at->second : nullptr;
		}
		const auto found = codes.find(a_code);
		if (found == codes.end()) {
			return nullptr;
		}
		const auto index = found->second;
		if (const auto known = glyphs.find(index); known != glyphs.end()) {
			return &known->second;
		}
		auto& glyph = glyphs[index];
		glyph.advance = advances[index];
		try {
			ReadShape(*file, shapes + offsets[index], unit, glyph);
		} catch (const std::exception&) {
			glyph.edges.clear();
		}
		return &glyph;
	}

	void Fonts::ReadLibrary(const std::string& a_path, File a_raw, const std::function<void(const std::string&)>& a_warn)
	{
		if (a_raw.size() < 21 || a_raw[1] != 'W' && a_raw[1] != 'F' || a_raw[2] != 'S' && a_raw[2] != 'X') {
			throw std::runtime_error(std::format("{} is no .swf file", a_path));
		}
		auto file = std::make_shared<File>();
		if (a_raw[0] == 'C') {
			const auto size = Get<std::uint32_t>(a_raw, 4);
			const auto body = Inflate::Zlib(std::span(a_raw).subspan(8), size > 8 ? size - 8 : 0);
			file->assign(a_raw.begin(), a_raw.begin() + 8);
			file->insert(file->end(), body.begin(), body.end());
		} else {
			*file = std::move(a_raw);
		}
		const auto& data = *file;
		std::size_t at = 8 + (5 + 4 * static_cast<std::size_t>(data[8] >> 3) + 7) / 8 + 4;
		while (at + 2 <= data.size()) {
			const auto  head = Get<std::uint16_t>(data, at);
			const int   tag = head >> 6;
			std::size_t length = head & 63u;
			at += 2;
			if (length == 63) {
				length = Get<std::uint32_t>(data, at);
				at += 4;
			}
			if (tag == 0) {
				break;
			}
			if (tag == 1005) {
				a_warn(std::format("{} has a font packed in a way that can't be read", a_path));
			}
			if (tag == 48 || tag == 75) {
				auto        font = std::make_unique<Font>();
				const auto  flags = Get<std::uint8_t>(data, at + 2);
				std::size_t p = at + 5 + Get<std::uint8_t>(data, at + 4);
				if (p + 2 > data.size()) {
					break;
				}
				font->name.assign(reinterpret_cast<const char*>(data.data()) + at + 5, p - at - 5);
				while (!font->name.empty() && font->name.back() == '\0') {
					font->name.pop_back();
				}
				font->bold = flags & 1;
				font->italic = flags & 2;
				font->file = file;
				font->unit = tag == 75 ? 20480.0f : 1024.0f;
				const std::size_t count = Get<std::uint16_t>(data, p);
				p += 2;
				font->shapes = p;
				const std::size_t wide = flags & 8 ? 4 : 2;
				const auto        offset = [&](std::size_t a_index) -> std::size_t {
                    return wide == 4 ? Get<std::uint32_t>(data, p + a_index * 4) : Get<std::uint16_t>(data, p + a_index * 2);
				};
				if (count) {
					const std::size_t codeSize = flags & 4 ? 2 : 1;
					const std::size_t codes = p + offset(count);
					const std::size_t metrics = codes + count * codeSize;
					for (std::size_t i = 0; i < count; ++i) {
						font->offsets.push_back(static_cast<std::uint32_t>(offset(i)));
						const char32_t code = codeSize == 2 ? Get<std::uint16_t>(data, codes + i * 2) : Get<std::uint8_t>(data, codes + i);
						font->codes.try_emplace(code, static_cast<std::uint32_t>(i));
						// (a font without its layout: no widths)
						font->advances.push_back(flags & 0x80 ? static_cast<float>(Get<std::int16_t>(data, metrics + 6 + i * 2)) / font->unit : 0.5f);
					}
					if (flags & 0x80) {
						font->ascent = static_cast<float>(Get<std::uint16_t>(data, metrics)) / font->unit;
						font->descent = static_cast<float>(Get<std::uint16_t>(data, metrics + 2)) / font->unit;
					}
					fonts.push_back(std::move(font));
				}
			}
			at += length;
		}
	}

	void Fonts::Load(const ReadFile& a_read, const std::string& a_language, const std::function<void(const std::string&)>& a_warn)
	{
		fonts.clear();
		names.clear();
		// (the game's files have short names for the languages, its setting has long ones)
		const auto language = Lower(a_language);
		const auto brief = language == "japanese" ? "ja" : language == "chinese" ? "cn" : language == "russian" ? "ru" : language == "polish" ? "pl" : "";
		for (const auto& name : { std::string(brief), language }) {
			if (name.empty() || name == "english") {
				continue;
			}
			if (const auto list = a_read(std::format("Interface\\FontConfig_{}.txt", name)); !list.empty()) {
				ReadList(list, a_read, a_warn);
				break;
			}
		}
		// no list of its own, or its fonts can't be read: the common one
		if (!Has("$SkyrimBooks")) {
			auto list = a_read("Interface\\FontConfig.txt");
			if (list.empty()) {
				a_warn("the game's font list (Interface\\FontConfig.txt) wasn't found");
				constexpr auto kEnglish = "fontlib \"Interface\\fonts_en.swf\""sv;
				list.assign(kEnglish.begin(), kEnglish.end());
			}
			ReadList(list, a_read, a_warn);
		}
	}

	bool Fonts::Has(std::string_view a_name) const
	{
		const auto mapped = names.find(Lower(a_name));
		return mapped != names.end() && std::ranges::any_of(fonts, [&](const auto& a_font) { return Lower(a_font->name) == Lower(mapped->second.first); });
	}

	void Fonts::ReadList(const File& a_list, const ReadFile& a_read, const std::function<void(const std::string&)>& a_warn)
	{
		std::string text;
		if (a_list.size() > 2 && a_list[0] == 0xFF && a_list[1] == 0xFE) {
			for (std::size_t i = 2; i + 1 < a_list.size(); i += 2) {
				text += a_list[i + 1] ? '?' : static_cast<char>(a_list[i]);
			}
		} else {
			text.assign(a_list.begin(), a_list.end());
		}
		std::vector<std::string> libraries;
		for (std::size_t at = 0; at < text.size();) {
			const auto  end = std::min(text.find('\n', at), text.size());
			std::string line = text.substr(at, end - at);
			at = end + 1;
			line.erase(0, std::min(line.find_first_not_of(" \t\xEF\xBB\xBF"), line.size()));
			std::vector<std::string> quoted;
			std::size_t              from = 0;
			for (std::size_t open; (open = line.find('"', from)) != std::string::npos;) {
				const auto close = line.find('"', open + 1);
				if (close == std::string::npos) {
					break;
				}
				quoted.push_back(line.substr(open + 1, close - open - 1));
				from = close + 1;
			}
			const auto word = Lower(line.substr(0, line.find_first_of(" \t\"")));
			if (word == "fontlib" && !quoted.empty()) {
				libraries.push_back(quoted[0]);
			} else if ((word == "map" || word == "alias") && quoted.size() >= 2) {
				auto style = Lower(line.substr(from));
				style.erase(0, std::min(style.find_first_not_of(" \t"), style.size()));
				style.erase(std::min(style.find_first_of(" \t\r"), style.size()));
				names[Lower(quoted[0])] = { quoted[1], style };
			}
		}
		for (const auto& path : libraries) {
			try {
				auto file = a_read(path);
				if (file.empty()) {
					a_warn(std::format("{} of the font list wasn't found", path));
					continue;
				}
				ReadLibrary(path, std::move(file), a_warn);
			} catch (const std::exception& error) {
				a_warn(std::format("{}: {}", path, error.what()));
			}
		}
	}

	const Font* Fonts::Find(std::string_view a_name, bool a_bold) const
	{
		std::string name = Lower(a_name);
		bool        bold = a_bold;
		if (const auto mapped = names.find(name); mapped != names.end()) {
			name = Lower(mapped->second.first);
			bold = bold || mapped->second.second.find("bold") != std::string::npos;
		}
		const Font* best = nullptr;
		for (const auto& font : fonts) {
			if (Lower(font->name) == name && (!best || (font->bold == bold && best->bold != bold))) {
				best = font.get();
			}
		}
		if (best) {
			return best;
		}
		return a_name != "$SkyrimBooks" ? Find("$SkyrimBooks", a_bold) : fonts.empty() ? nullptr : fonts.front().get();
	}

	// The Turkish letters the game's western fonts lack: the font's own letter with the mark drawn to it.
	const Glyph* Fonts::Marked(const Font& a_font, char32_t a_code) const
	{
		enum class Sign
		{
			kBreve,
			kCedilla,
			kDot
		};
		char32_t base = 0;
		Sign     sign = Sign::kBreve;
		switch (a_code) {
		case 0x011E: base = U'G'; break;
		case 0x011F: base = U'g'; break;
		case 0x015E: base = U'S'; sign = Sign::kCedilla; break;
		case 0x015F: base = U's'; sign = Sign::kCedilla; break;
		case 0x0130: base = U'I'; sign = Sign::kDot; break;
		default: return nullptr;
		}
		const auto [at, fresh] = marked.try_emplace({ &a_font, a_code });
		if (!fresh) {
			return at->second ? &*at->second : nullptr;
		}
		const auto plain = a_font.Find(base);
		if (!plain || plain->edges.empty()) {
			return nullptr;
		}
		Glyph glyph = *plain;
		float left = FLT_MAX, right = -FLT_MAX, top = FLT_MAX, bottom = -FLT_MAX, area = 0.0f;
		for (const auto& [from, to] : glyph.edges) {
			left = std::min(left, from.x);
			right = std::max(right, from.x);
			top = std::min(top, from.y);
			bottom = std::max(bottom, from.y);
			area += from.x * to.y - to.x * from.y;
		}
		const float        middle = (left + right) * 0.5f;
		std::vector<Point> shape;
		if (sign == Sign::kBreve) {
			// a bowl, thick in the middle
			constexpr int   kSteps = 14;
			constexpr float kHalf = 0.115f, kDeep = 0.085f, kThick = 0.055f, kGap = 0.045f;
			const float     edge = top - kGap - kDeep;
			for (int i = 0; i <= kSteps; ++i) {
				const float t = -1.0f + 2.0f * static_cast<float>(i) / kSteps;
				shape.push_back({ middle + t * kHalf, edge + kDeep * (1.0f - t * t) });
			}
			for (int i = kSteps; i >= 0; --i) {
				const float t = -1.0f + 2.0f * static_cast<float>(i) / kSteps;
				shape.push_back({ middle + t * kHalf * 0.86f, edge - 0.008f + (kDeep - kThick) * (1.0f - t * t) });
			}
		} else if (sign == Sign::kCedilla) {
			// a short tail to the left, from the letter's foot
			const float foot = bottom - 0.012f;
			for (const auto& [x, y] : { Point{ -0.012f, 0.0f }, Point{ 0.040f, 0.0f }, Point{ 0.026f, 0.042f }, Point{ 0.066f, 0.062f }, Point{ 0.078f, 0.098f }, Point{ 0.060f, 0.138f },
					 Point{ 0.014f, 0.168f }, Point{ -0.060f, 0.182f }, Point{ -0.066f, 0.164f }, Point{ -0.012f, 0.146f }, Point{ 0.012f, 0.120f }, Point{ 0.008f, 0.096f }, Point{ -0.034f, 0.078f } }) {
				shape.push_back({ middle + x, foot + y });
			}
		} else {
			// (a pen's dot stands on its corner)
			constexpr float kHalf = 0.062f;
			const float     y = top - 0.05f - kHalf;
			shape = { { middle, y - kHalf }, { middle + kHalf, y }, { middle, y + kHalf }, { middle - kHalf, y } };
		}
		float own = 0.0f;
		for (std::size_t i = 0; i < shape.size(); ++i) {
			const auto& from = shape[i];
			const auto& to = shape[(i + 1) % shape.size()];
			own += from.x * to.y - to.x * from.y;
		}
		if ((own < 0.0f) != (area < 0.0f)) {
			std::ranges::reverse(shape);  // (outlines count by the way they run)
		}
		for (std::size_t i = 0; i < shape.size(); ++i) {
			glyph.edges.push_back({ shape[i], shape[(i + 1) % shape.size()] });
		}
		at->second = std::move(glyph);
		return &*at->second;
	}

	Letter Fonts::FindLetter(const Font* a_font, char32_t a_code) const
	{
		// (some Asian fonts list letters they have no outline for: another one may have it)
		const bool blank = a_code < 0x2E80 || a_code == 0x3000;
		const auto drawn = [&](const Font* a_from) {
			const auto glyph = a_from ? a_from->Find(a_code) : nullptr;
			return glyph && (blank || !glyph->edges.empty()) ? glyph : nullptr;
		};
		if (a_font) {
			if (const auto glyph = drawn(a_font)) {
				return { a_font, glyph };
			}
			if (const auto glyph = Marked(*a_font, a_code)) {
				return { a_font, glyph };
			}
		}
		if (a_code == 0xA0) {
			return FindLetter(a_font, U' ');
		}
		if (a_code == 0x3000) {
			// (a letter's width of nothing)
			static const Glyph kWideSpace{ {}, 1.0f };
			return { a_font, &kWideSpace };
		}
		if (a_code == U'\t' || a_code < 0x20 || a_code == 0xAD || (a_code >= 0x200B && a_code <= 0x200F) || a_code == 0xFEFF) {
			return {};
		}
		for (const auto name : { "$SkyrimBooks", "$HandwrittenFont", "$EverywhereMediumFont", "$EverywhereFont" }) {
			const auto font = Find(name);
			if (const auto glyph = drawn(font)) {
				return { font, glyph };
			}
		}
		for (const auto& font : fonts) {
			if (const auto glyph = drawn(font.get())) {
				return { font.get(), glyph };
			}
		}
		// the typographic signs a font may lack
		const char32_t plain = a_code == 0x2018 || a_code == 0x2019 ? U'\'' : a_code == 0x201C || a_code == 0x201D ? U'"' : a_code == 0x2013 || a_code == 0x2014 ? U'-' : 0;
		if (plain) {
			return FindLetter(a_font, plain);
		}
		const auto glyph = drawn(other);
		return glyph ? Letter{ other, glyph } : Letter{};
	}

	std::u32string Decode(std::string_view a_text, const std::string& a_language)
	{
		std::u32string           text;
		std::vector<std::size_t> strange;  // bytes that aren't UTF-8: where in the text they are
		std::size_t              letters = 0;  // of more than one byte
		text.reserve(a_text.size());
		for (std::size_t i = 0; i < a_text.size();) {
			const auto        c = static_cast<std::uint8_t>(a_text[i]);
			const std::size_t more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 9;
			bool              valid = more != 9 && i + more < a_text.size();
			char32_t          code = more == 0 ? c : c & (0x3Fu >> more);
			for (std::size_t k = 1; valid && k <= more; ++k) {
				const auto next = static_cast<std::uint8_t>(a_text[i + k]);
				valid = (next & 0xC0) == 0x80;
				code = code << 6 | (next & 0x3Fu);
			}
			if (!valid) {
				strange.push_back(text.size());
				text += c;
				++i;
				continue;
			}
			text += code;
			letters += more > 0 ? 1 : 0;
			i += more + 1;
		}
		if (strange.empty()) {
			return text;
		}
		static constexpr std::array<char16_t, 32> k1252{ 0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
			0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178 };
		static constexpr std::array<char16_t, 128> k1251{ 0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
			0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x98, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
			0xA0, 0x040E, 0x045E, 0x0408, 0xA4, 0x0490, 0xA6, 0xA7, 0x0401, 0xA9, 0x0404, 0xAB, 0xAC, 0xAD, 0xAE, 0x0407,
			0xB0, 0xB1, 0x0406, 0x0456, 0x0491, 0xB5, 0xB6, 0xB7, 0x0451, 0x2116, 0x0454, 0xBB, 0x0458, 0x0405, 0x0455, 0x0457 };
		static constexpr std::array<char16_t, 128> k1250{ 0x20AC, 0x81, 0x201A, 0x83, 0x201E, 0x2026, 0x2020, 0x2021, 0x88, 0x2030, 0x0160, 0x2039, 0x015A, 0x0164, 0x017D, 0x0179,
			0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x98, 0x2122, 0x0161, 0x203A, 0x015B, 0x0165, 0x017E, 0x017A,
			0xA0, 0x02C7, 0x02D8, 0x0141, 0xA4, 0x0104, 0xA6, 0xA7, 0xA8, 0xA9, 0x015E, 0xAB, 0xAC, 0xAD, 0xAE, 0x017B,
			0xB0, 0xB1, 0x02DB, 0x0142, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0x0105, 0x015F, 0xBB, 0x013D, 0x02DD, 0x013E, 0x017C,
			0x0154, 0xC1, 0xC2, 0x0102, 0xC4, 0x0139, 0x0106, 0xC7, 0x010C, 0xC9, 0x0118, 0xCB, 0x011A, 0xCD, 0xCE, 0x010E,
			0x0110, 0x0143, 0x0147, 0xD3, 0xD4, 0x0150, 0xD6, 0xD7, 0x0158, 0x016E, 0xDA, 0x0170, 0xDC, 0xDD, 0x0162, 0xDF,
			0x0155, 0xE1, 0xE2, 0x0103, 0xE4, 0x013A, 0x0107, 0xE7, 0x010D, 0xE9, 0x0119, 0xEB, 0x011B, 0xED, 0xEE, 0x010F,
			0x0111, 0x0144, 0x0148, 0xF3, 0xF4, 0x0151, 0xF6, 0xF7, 0x0159, 0x016F, 0xFA, 0x0171, 0xFC, 0xFD, 0x0163, 0x02D9 };
		const auto language = Lower(a_language);
		const bool cyrillic = language == "russian" || language == "ru" || language == "ukrainian" || language == "ua" || language == "bulgarian";
		const bool central = language == "polish" || language == "pl" || language == "czech" || language == "cz" || language == "hungarian";
		const bool turkish = language == "turkish" || language == "tr";
		const auto western = [&](std::uint8_t a_code) -> char32_t {
			if (turkish) {
				switch (a_code) {
				case 0xD0: return 0x011E;
				case 0xDD: return 0x0130;
				case 0xDE: return 0x015E;
				case 0xF0: return 0x011F;
				case 0xFD: return 0x0131;
				case 0xFE: return 0x015F;
				default: break;
				}
			}
			return a_code < 0xA0 ? k1252[a_code - 0x80u] : static_cast<char32_t>(a_code);
		};
		const auto old = [&](std::uint8_t a_code) -> char32_t {
			return a_code < 0x80 ? a_code : cyrillic ? (a_code >= 0xC0 ? static_cast<char32_t>(0x0410 + a_code - 0xC0) : k1251[a_code - 0x80u]) : central ? k1250[a_code - 0x80u] : western(a_code);
		};
		if (letters > strange.size() * 4) {
			for (const auto at : strange) {
				text[at] = old(static_cast<std::uint8_t>(text[at]));
			}
			return text;
		}
		text.clear();
		for (const auto raw : a_text) {
			text += old(static_cast<std::uint8_t>(raw));
		}
		return text;
	}

	// ---- pages

	std::vector<Page> SetPages(std::u32string_view a_text, const Setting& a_setting, const Fonts& a_fonts, const LoadImage& a_load)
	{
		constexpr float   kGutter = 2.0f;  // a text field's own margin
		const auto        text = Parse(a_text, a_setting, a_fonts, a_load);
		std::vector<Page> pages(1);
		const float       width = a_setting.width - 2.0f * kGutter;
		float             y = a_setting.top + kGutter;
		const auto        newPage = [&]() {
            pages.emplace_back();
            y = a_setting.top + kGutter;
		};
		struct Placed
		{
			Item   item;
			Letter letter;
			float  width{ 0.0f };
		};
		const auto put = [&](std::span<const Placed> a_line, const Paragraph& a_paragraph, bool a_last) {
			while (!a_line.empty() && a_line.back().item.code && Space(a_line.back().item.code)) {
				a_line = a_line.first(a_line.size() - 1);
			}
			const auto& own = text.styles[a_line.empty() ? a_paragraph.style : a_line.front().item.style];
			float       ascent = own.font ? own.font->ascent * own.size : 0.0f;
			float       descent = own.font ? own.font->descent * own.size : 0.0f;
			float       taken = 0.0f;
			float       shrink = 1.0f;  // (a picture bigger than the page)
			int         gaps = 0;
			for (const auto& placed : a_line) {
				taken += placed.width;
				if (!placed.item.code) {
					const auto& plate = text.plates[placed.item.plate];
					shrink = std::min({ shrink, width / plate.width, (a_setting.height - a_setting.top - 2.0f * kGutter - descent) / plate.height });
				} else {
					const auto& style = text.styles[placed.item.style];
					if (style.font) {
						ascent = std::max(ascent, style.font->ascent * style.size);
						descent = std::max(descent, style.font->descent * style.size);
					}
					gaps += Space(placed.item.code) ? 1 : 0;
				}
			}
			for (const auto& placed : a_line) {
				if (!placed.item.code) {
					ascent = std::max(ascent, text.plates[placed.item.plate].height * shrink);
				}
			}
			if (y + ascent + descent > a_setting.height && y > a_setting.top + kGutter + 0.5f) {
				newPage();
			}
			auto&       page = pages.back();
			const float room = std::max(0.0f, width - taken * shrink);
			float       x = a_setting.left + kGutter + (a_paragraph.align == Align::kCenter ? room * 0.5f : a_paragraph.align == Align::kRight ? room : 0.0f);
			const float gap = a_paragraph.align == Align::kJustify && !a_last && gaps ? room / static_cast<float>(gaps) : 0.0f;
			for (const auto& placed : a_line) {
				const auto& style = text.styles[placed.item.style];
				float       advance = placed.width;
				if (!placed.item.code) {
					auto plate = text.plates[placed.item.plate];
					plate.width *= shrink;
					plate.height *= shrink;
					plate.x = x;
					plate.y = y + ascent - plate.height;
					advance = plate.width;
					page.plates.push_back(std::move(plate));
				} else {
					advance += Space(placed.item.code) ? gap : 0.0f;
					if (placed.letter.glyph && !placed.letter.glyph->edges.empty()) {
						page.marks.push_back({ placed.letter, x, y + ascent, style.size, style.color, style.bold && !placed.letter.font->bold, style.italic && !placed.letter.font->italic });
					}
					if (style.underline) {
						page.rules.push_back({ x, y + ascent + style.size * 0.08f, advance, style.size * 0.05f, style.color });
					}
				}
				x += advance;
			}
			y += ascent + descent;
		};
		for (const auto& paragraph : text.paragraphs) {
			if (PageBreak(paragraph)) {
				newPage();
				continue;
			}
			std::vector<Placed> line;
			float               taken = 0.0f;
			for (const auto& item : paragraph.items) {
				Placed placed{ item };
				if (item.code) {
					const auto& style = text.styles[item.style];
					placed.letter = a_fonts.FindLetter(style.font, item.code == U'\t' ? U' ' : item.code);
					placed.width = placed.letter.glyph ? placed.letter.glyph->advance * style.size * (item.code == U'\t' ? 4.0f : 1.0f) : 0.0f;
				} else {
					placed.width = text.plates[item.plate].width;
				}
				const bool space = item.code && Space(item.code) && item.code != 0xA0;
				if (!space && taken + placed.width > width && !line.empty()) {
					auto at = line.size();
					while (at > 0 && !MayBreak(line[at - 1].item.code, at < line.size() ? line[at].item.code : item.code)) {
						--at;
					}
					at = at > 0 ? at : line.size();
					put(std::span(line).first(at), paragraph, false);
					line.erase(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(at));
					taken = 0.0f;
					for (const auto& left : line) {
						taken += left.width;
					}
				}
				line.push_back(placed);
				taken += placed.width;
			}
			put(line, paragraph, true);
		}
		while (pages.size() > 1 && pages.back().Empty()) {
			pages.pop_back();
		}
		return pages;
	}

	void Draw(Canvas& a_canvas, const Glyph& a_glyph, float a_x, float a_y, float a_size, std::uint32_t a_color, bool a_italic)
	{
		if (a_glyph.edges.empty()) {
			return;
		}
		const auto at = [&](Point a_point) { return Point{ a_x + (a_point.x - (a_italic ? a_point.y * 0.2f : 0.0f)) * a_size, a_y + a_point.y * a_size }; };
		float      left = FLT_MAX, top = FLT_MAX, right = -FLT_MAX, bottom = -FLT_MAX;
		for (const auto& edge : a_glyph.edges) {
			for (const auto& end : edge) {
				const auto point = at(end);
				left = std::min(left, point.x);
				right = std::max(right, point.x);
				top = std::min(top, point.y);
				bottom = std::max(bottom, point.y);
			}
		}
		const int x0 = std::max(0, static_cast<int>(std::floor(left)));
		const int y0 = std::max(0, static_cast<int>(std::floor(top)));
		const int x1 = std::min(a_canvas.width, static_cast<int>(std::ceil(right)));
		const int y1 = std::min(a_canvas.height, static_cast<int>(std::ceil(bottom)));
		if (x1 <= x0 || y1 <= y0) {
			return;
		}
		Cover cover{ x1 - x0, y1 - y0 };
		cover.sums.assign(static_cast<std::size_t>(cover.width + 2) * static_cast<std::size_t>(cover.height), 0.0f);
		for (const auto& edge : a_glyph.edges) {
			auto a = at(edge[0]);
			auto b = at(edge[1]);
			a.x -= static_cast<float>(x0);
			b.x -= static_cast<float>(x0);
			a.y -= static_cast<float>(y0);
			b.y -= static_cast<float>(y0);
			cover.Line(a, b);
		}
		for (int y = 0; y < cover.height; ++y) {
			float       sum = 0.0f;
			const auto* line = cover.sums.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(cover.width + 2);
			auto*       out = a_canvas.pixels.data() + static_cast<std::size_t>(y + y0) * static_cast<std::size_t>(a_canvas.width) + x0;
			for (int x = 0; x < cover.width; ++x) {
				sum += line[x];
				Blend(out[x], a_color, std::min(std::abs(sum), 1.0f), a_canvas.paper);
			}
		}
	}

	void Draw(Canvas& a_canvas, const Picture::Image& a_image, float a_x, float a_y, float a_width, float a_height)
	{
		if (a_image.pixels.empty() || a_width <= 0.0f || a_height <= 0.0f) {
			return;
		}
		const float wide = static_cast<float>(a_image.width);
		const float high = static_cast<float>(a_image.height);
		// (made smaller: several samples a pixel)
		const int  across = std::clamp(static_cast<int>(std::ceil(wide / a_width * 1.5f)), 1, 8);
		const int  down = std::clamp(static_cast<int>(std::ceil(high / a_height * 1.5f)), 1, 8);
		const auto pixel = [&](int a_px, int a_py) {
			return a_image.pixels[static_cast<std::size_t>(std::clamp(a_py, 0, a_image.height - 1)) * static_cast<std::size_t>(a_image.width) + static_cast<std::size_t>(std::clamp(a_px, 0, a_image.width - 1))];
		};
		for (int y = std::max(0, static_cast<int>(std::floor(a_y))); y < std::min(a_canvas.height, static_cast<int>(std::ceil(a_y + a_height))); ++y) {
			for (int x = std::max(0, static_cast<int>(std::floor(a_x))); x < std::min(a_canvas.width, static_cast<int>(std::ceil(a_x + a_width))); ++x) {
				std::array<float, 4> sum{};
				for (int s = 0; s < across * down; ++s) {
					const float u = (static_cast<float>(x) + (static_cast<float>(s % across) + 0.5f) / static_cast<float>(across) - a_x) / a_width;
					const float v = (static_cast<float>(y) + (static_cast<float>(s / across) + 0.5f) / static_cast<float>(down) - a_y) / a_height;
					if (u < 0.0f || v < 0.0f || u >= 1.0f || v >= 1.0f) {
						continue;
					}
					const float px = u * wide - 0.5f;
					const float py = v * high - 0.5f;
					const float fx = px - std::floor(px);
					const float fy = py - std::floor(py);
					for (int k = 0; k < 4; ++k) {
						const auto  color = pixel(static_cast<int>(std::floor(px)) + (k & 1), static_cast<int>(std::floor(py)) + (k >> 1));
						const float w = ((k & 1) ? fx : 1.0f - fx) * ((k >> 1) ? fy : 1.0f - fy) * static_cast<float>(color >> 24);
						sum[0] += w * static_cast<float>(color & 255);
						sum[1] += w * static_cast<float>(color >> 8 & 255);
						sum[2] += w * static_cast<float>(color >> 16 & 255);
						sum[3] += w;
					}
				}
				if (sum[3] <= 0.0f) {
					continue;
				}
				const auto part = [&](std::size_t a_channel) { return static_cast<std::uint32_t>(std::min(sum[a_channel] / sum[3] + 0.5f, 255.0f)); };
				Blend(a_canvas.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(a_canvas.width) + static_cast<std::size_t>(x)],
					part(0) | part(1) << 8 | part(2) << 16 | 0xFF000000u, sum[3] / (255.0f * static_cast<float>(across * down)), a_canvas.paper);
			}
		}
	}

	void Draw(Canvas& a_canvas, const Page& a_page, float a_x, float a_y, float a_scale)
	{
		for (const auto& plate : a_page.plates) {
			if (plate.image) {
				Draw(a_canvas, *plate.image, a_x + plate.x * a_scale, a_y + plate.y * a_scale, plate.width * a_scale, plate.height * a_scale);
			}
		}
		for (const auto& mark : a_page.marks) {
			const float x = a_x + mark.x * a_scale;
			const float y = a_y + mark.y * a_scale;
			const float size = mark.size * a_scale;
			Draw(a_canvas, *mark.letter.glyph, x, y, size, mark.color, mark.italic);
			if (mark.bold) {
				Draw(a_canvas, *mark.letter.glyph, x + size * 0.03f, y, size, mark.color, mark.italic);
			}
		}
		for (const auto& rule : a_page.rules) {
			Glyph       bar;
			const Point a{ 0.0f, 0.0f }, b{ rule.width, 0.0f }, c{ rule.width, rule.height }, d{ 0.0f, rule.height };
			bar.edges = { { a, b }, { b, c }, { c, d }, { d, a } };
			Draw(a_canvas, bar, a_x + rule.x * a_scale, a_y + rule.y * a_scale, a_scale, rule.color);
		}
	}

	float Width(const Fonts& a_fonts, const Font* a_font, std::u32string_view a_text, float a_size)
	{
		float width = 0.0f;
		for (const auto c : a_text) {
			const auto letter = a_fonts.FindLetter(a_font, c);
			width += letter.glyph ? letter.glyph->advance * a_size : 0.0f;
		}
		return width;
	}

	void DrawLine(Canvas& a_canvas, const Fonts& a_fonts, const Font* a_font, std::u32string_view a_text, float a_x, float a_y, float a_size, std::uint32_t a_color)
	{
		for (const auto c : a_text) {
			const auto letter = a_fonts.FindLetter(a_font, c);
			if (letter.glyph) {
				Draw(a_canvas, *letter.glyph, a_x, a_y, a_size, a_color);
				a_x += letter.glyph->advance * a_size;
			}
		}
	}
}
