#include "Strips.h"

namespace Strips
{
	namespace
	{
		// a box with round corners
		Typeset::Glyph Box(float a_width, float a_height, float a_radius)
		{
			std::vector<Typeset::Point> around;
			constexpr int               kSteps = 6;
			for (int corner = 0; corner < 4; ++corner) {
				const float x = corner == 0 || corner == 3 ? a_width - a_radius : a_radius;
				const float y = corner < 2 ? a_height - a_radius : a_radius;
				for (int i = 0; i <= kSteps; ++i) {
					const float angle = (static_cast<float>(corner) + static_cast<float>(i) / kSteps) * 1.5707963f;
					around.push_back({ x + std::cos(angle) * a_radius, y + std::sin(angle) * a_radius });
				}
			}
			Typeset::Glyph box;
			for (std::size_t i = 0; i < around.size(); ++i) {
				box.edges.push_back({ around[i], around[(i + 1) % around.size()] });
			}
			return box;
		}
	}

	Typeset::Canvas Draw(const Typeset::Fonts& a_fonts, const std::vector<Hint>& a_hints, const FindIcon& a_icon, float a_size, int a_width,
		const Translate& a_translate, const Typeset::Font* a_other)
	{
		const auto* font = a_fonts.Find("$EverywhereMediumFont");
		bool        translated = static_cast<bool>(a_translate);
		if (translated) {
			std::u32string all;
			for (const auto& hint : a_hints) {
				all += Typeset::Decode(a_translate(hint.text), {});
				if (!hint.more.empty()) {
					all += Typeset::Decode(a_translate(hint.more), {});
				}
				for (const auto& key : hint.keys) {
					all += Typeset::Decode(a_translate(key.name), {});
				}
			}
			if (!font || !std::ranges::all_of(all, [&](char32_t c) { return font->Find(c); })) {
				if (a_other && std::ranges::all_of(all, [&](char32_t c) { return a_other->Find(c); })) {
					font = a_other;
				} else {
					translated = std::ranges::all_of(all, [&](char32_t c) { return a_fonts.FindLetter(font, c).glyph; });
				}
			}
		}
		const float                     pad = std::round(a_size * 0.35f);
		const float                     line = std::round(a_size * 2.05f);
		const float                     tall = std::round(a_size * 1.45f);  // a key's box
		const float                     high = std::round(a_size * 1.8f);   // an icon (it has a margin of its own)
		const float                     gap = std::round(a_size * 1.5f);
		const auto                      decode = [&](const std::string& a_text) { return Typeset::Decode(translated ? a_translate(a_text) : a_text, {}); };
		struct Piece
		{
			std::u32string text;
			bool           key;
			float          x;
			float          width;

			std::shared_ptr<const Picture::Image> icon{};
		};
		struct Line
		{
			std::vector<Piece> pieces;
			float              width{ 0.0f };
		};
		std::vector<Line> lines(1);
		for (const auto& hint : a_hints) {
			std::vector<Piece> pieces;
			float              width = 0.0f;
			for (const auto& key : hint.keys) {
				if (const auto icon = a_icon && !key.icon.empty() ? a_icon(key.icon) : nullptr) {
					const float wide = std::round(high * static_cast<float>(icon->width) / static_cast<float>(icon->height));
					pieces.push_back({ {}, true, width, wide, icon });
					width += wide + pad * 0.25f;
					continue;
				}
				const auto  text = decode(key.name);
				const float box = std::max(Typeset::Width(a_fonts, font, text, a_size) + pad * 2.0f, a_size * 1.4f);
				pieces.push_back({ text, true, width, box });
				width += box + pad * 0.6f;
			}
			const auto  text = hint.more.empty() ? decode(hint.text) : decode(hint.text) + Typeset::Decode(" ", {}) + decode(hint.more);
			const float wide = Typeset::Width(a_fonts, font, text, a_size);
			width += pad * 0.4f;
			pieces.push_back({ text, false, width, wide });
			width += wide;
			if (!lines.back().pieces.empty() && lines.back().width + gap + width > static_cast<float>(a_width)) {
				lines.emplace_back();
			}
			auto&       last = lines.back();
			const float from = last.pieces.empty() ? 0.0f : last.width + gap;
			for (auto& piece : pieces) {
				piece.x += from;
				last.pieces.push_back(std::move(piece));
			}
			last.width = from + width;
		}
		float most = 0.0f;
		for (const auto& entry : lines) {
			most = std::max(most, entry.width);
		}
		Typeset::Canvas canvas;
		if (most > 0.0f) {
			canvas.Make(static_cast<int>(most) + 8, static_cast<int>(line * static_cast<float>(lines.size())) + 8, 0x00FFFFFF);
			for (std::size_t i = 0; i < lines.size(); ++i) {
				const float top = 2.0f + line * static_cast<float>(i);
				const float left = std::round((static_cast<float>(canvas.width) - lines[i].width) * 0.5f);
				for (const auto& piece : lines[i].pieces) {
					const float middle = top + high * 0.5f;
					const float base = middle + a_size * 0.34f;
					const float x = left + piece.x;
					if (piece.icon) {
						Typeset::Draw(canvas, *piece.icon, std::round(x), top, piece.width, high);
					} else if (piece.key) {
						const float box = std::round(middle - tall * 0.5f);
						const float rim = std::max(1.0f, a_size * 0.07f);
						Typeset::Draw(canvas, Box(piece.width, tall, a_size * 0.28f), x, box, 1.0f, 0xE0E8EEF2);
						Typeset::Draw(canvas, Box(piece.width - rim * 2.0f, tall - rim * 2.0f, a_size * 0.22f), x + rim, box + rim, 1.0f, 0xF0201A16);
						const float wide = Typeset::Width(a_fonts, font, piece.text, a_size);
						Typeset::DrawLine(canvas, a_fonts, font, piece.text, x + (piece.width - wide) * 0.5f, base, a_size, 0xFFFFFFFF);
					} else {
						const float shade = std::max(1.0f, a_size * 0.07f);
						for (const auto& [dx, dy] : { std::pair{ shade, shade }, std::pair{ -shade, shade }, std::pair{ shade, -shade }, std::pair{ -shade, -shade } }) {
							Typeset::DrawLine(canvas, a_fonts, font, piece.text, x + dx, base + dy, a_size, 0x90000000);
						}
						Typeset::DrawLine(canvas, a_fonts, font, piece.text, x, base, a_size, 0xFFFFFFFF);
					}
				}
			}
		}
		return canvas;
	}
}
