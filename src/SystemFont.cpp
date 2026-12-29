#include "SystemFont.h"

#include <Windows.h>

namespace SystemFont
{
	namespace
	{
		using Typeset::Glyph;
		using Typeset::Point;

		constexpr int kEm = 2048;  // the size the outlines are read at

		const wchar_t* FaceFor(const std::string& a_language)
		{
			return a_language == "japanese"           ? L"Yu Gothic UI" :
			       a_language == "korean"             ? L"Malgun Gothic" :
			       a_language == "chinese"            ? L"Microsoft JhengHei UI" :
			       a_language == "chinese_simplified" ? L"Microsoft YaHei UI" :
			                                            L"Segoe UI";
		}

		Point At(const POINTFX& a_point)
		{
			const auto value = [](const FIXED& a_fixed) { return (static_cast<float>(a_fixed.value) + static_cast<float>(a_fixed.fract) / 65536.0f) / kEm; };
			return { value(a_point.x), -value(a_point.y) };
		}

		// The outlines GetGlyphOutline gives (lines, curves of the 2nd and 3rd degree) in straight pieces.
		void ReadOutlines(const std::vector<std::uint8_t>& a_data, Glyph& a_glyph)
		{
			constexpr int kSteps = 6;
			for (std::size_t from = 0; from + sizeof(TTPOLYGONHEADER) <= a_data.size();) {
				const auto header = reinterpret_cast<const TTPOLYGONHEADER*>(a_data.data() + from);
				const auto end = std::min(from + header->cb, a_data.size());
				const auto start = At(header->pfxStart);
				auto       pen = start;
				const auto line = [&](Point a_to) {
					if (a_to.x != pen.x || a_to.y != pen.y) {
						a_glyph.edges.push_back({ pen, a_to });
						pen = a_to;
					}
				};
				const auto curve = [&](Point a_b, Point a_c, Point a_d) {
					const auto a = pen;
					for (int i = 1; i <= kSteps; ++i) {
						const float t = static_cast<float>(i) / kSteps, u = 1.0f - t;
						const float wa = u * u * u, wb = 3.0f * u * u * t, wc = 3.0f * u * t * t, wd = t * t * t;
						line({ a.x * wa + a_b.x * wb + a_c.x * wc + a_d.x * wd, a.y * wa + a_b.y * wb + a_c.y * wc + a_d.y * wd });
					}
				};
				for (auto at = from + sizeof(TTPOLYGONHEADER); at + offsetof(TTPOLYCURVE, apfx) <= end;) {
					const auto  part = reinterpret_cast<const TTPOLYCURVE*>(a_data.data() + at);
					const int   count = part->cpfx;
					const auto* points = part->apfx;
					at += offsetof(TTPOLYCURVE, apfx) + static_cast<std::size_t>(count) * sizeof(POINTFX);
					if (at > end) {
						break;
					}
					if (part->wType == TT_PRIM_LINE) {
						for (int i = 0; i < count; ++i) {
							line(At(points[i]));
						}
					} else if (part->wType == TT_PRIM_QSPLINE) {
						for (int i = 0; i + 1 < count; ++i) {
							const auto a = pen, b = At(points[i]), next = At(points[i + 1]);
							const auto to = i + 2 < count ? Point{ (b.x + next.x) * 0.5f, (b.y + next.y) * 0.5f } : next;
							const auto third = [](Point a_end, Point a_middle) { return Point{ (a_end.x + a_middle.x * 2.0f) / 3.0f, (a_end.y + a_middle.y * 2.0f) / 3.0f }; };
							curve(third(a, b), third(to, b), to);
						}
					} else {
						for (int i = 0; i + 2 < count; i += 3) {
							curve(At(points[i]), At(points[i + 1]), At(points[i + 2]));
						}
					}
				}
				line(start);
				if (header->cb < sizeof(TTPOLYGONHEADER)) {
					break;
				}
				from = end;
			}
		}

		class Reader
		{
		public:
			explicit Reader(const wchar_t* a_face) :
				screen(CreateCompatibleDC(nullptr)),
				font(CreateFontW(-kEm, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, a_face))
			{
				if (screen && font) {
					SelectObject(screen, font);
				}
			}
			~Reader()
			{
				DeleteDC(screen);
				DeleteObject(font);
			}
			Reader(const Reader&) = delete;
			Reader& operator=(const Reader&) = delete;

			bool Read(char32_t a_code, Glyph& a_glyph) const
			{
				const auto letter = static_cast<wchar_t>(a_code);
				WORD       index = 0xFFFF;
				if (!screen || !font || a_code > 0xFFFF || GetGlyphIndicesW(screen, &letter, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR || index == 0xFFFF) {
					return false;
				}
				constexpr UINT  kFormat = GGO_NATIVE | GGO_UNHINTED | GGO_GLYPH_INDEX;
				constexpr MAT2  kPlain{ { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
				GLYPHMETRICS    metrics{};
				const auto      size = GetGlyphOutlineW(screen, index, kFormat, &metrics, 0, nullptr, &kPlain);
				if (size == GDI_ERROR) {
					return false;
				}
				a_glyph.advance = static_cast<float>(metrics.gmCellIncX) / kEm;
				if (size > 0) {
					std::vector<std::uint8_t> data(size);
					if (GetGlyphOutlineW(screen, index, kFormat, &metrics, size, data.data(), &kPlain) == GDI_ERROR) {
						return false;
					}
					ReadOutlines(data, a_glyph);
				}
				return true;
			}

		private:
			HDC   screen;
			HFONT font;
		};
	}

	const Typeset::Font* Get(const std::string& a_language)
	{
		static std::map<std::wstring, Typeset::Font> fonts;
		const std::wstring                           face = FaceFor(a_language);
		const auto [at, fresh] = fonts.try_emplace(face);
		if (fresh) {
			at->second.read = [reader = std::make_shared<Reader>(face.c_str())](char32_t a_code, Glyph& a_glyph) { return reader->Read(a_code, a_glyph); };
		}
		return &at->second;
	}
}
