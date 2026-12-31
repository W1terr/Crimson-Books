#include "SystemFont.h"

#include <Windows.h>

namespace SystemFont
{
	namespace
	{
		using Typeset::Glyph;
		using Typeset::Point;

		constexpr int kEm = 2048;  // the size the outlines are read at

		struct Script
		{
			std::string_view              language;
			DWORD                         charset;
			std::array<const wchar_t*, 4> faces;  // the first one there is that has the letter
		};

		constexpr std::array kScripts{
			Script{ "", DEFAULT_CHARSET, { L"Segoe UI", L"Arial" } },
			Script{ "japanese", SHIFTJIS_CHARSET, { L"Yu Gothic UI", L"Yu Gothic", L"Meiryo", L"MS Gothic" } },
			Script{ "korean", HANGUL_CHARSET, { L"Malgun Gothic", L"Gulim", L"Batang" } },
			Script{ "chinese", CHINESEBIG5_CHARSET, { L"Microsoft JhengHei UI", L"Microsoft JhengHei", L"MingLiU" } },
			Script{ "chinese_simplified", GB2312_CHARSET, { L"Microsoft YaHei UI", L"Microsoft YaHei", L"SimSun" } },
		};

		const Script& ScriptOf(std::string_view a_language)
		{
			const auto found = std::ranges::find(kScripts, a_language, &Script::language);
			return found != kScripts.end() ? *found : kScripts.front();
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
			Reader(const wchar_t* a_face, DWORD a_charset) :
				screen(CreateCompatibleDC(nullptr)),
				font(CreateFontW(-kEm, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, a_charset, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, a_face))
			{
				if (screen && font) {
					SelectObject(screen, font);
				}
				// (a font that isn't there is quietly replaced by some other)
				std::array<wchar_t, LF_FACESIZE> face{};
				there = screen && font && GetTextFaceW(screen, LF_FACESIZE, face.data()) > 0 && (!*a_face || _wcsicmp(face.data(), a_face) == 0);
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
				if (!there || a_code > 0xFFFF || GetGlyphIndicesW(screen, &letter, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR || index == 0xFFFF) {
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
			bool  there{ false };
		};

		// all fonts of a script one after the other
		class Chain
		{
		public:
			explicit Chain(const Script& a_script) :
				script(a_script) {}

			bool Read(char32_t a_code, Glyph& a_glyph)
			{
				for (std::size_t i = 0; i <= script.faces.size(); ++i) {
					const bool last = i == script.faces.size();  // (whatever Windows has for these letters)
					if (!last && !script.faces[i]) {
						continue;
					}
					if (!readers[i]) {
						readers[i] = std::make_unique<Reader>(last ? L"" : script.faces[i], script.charset);
					}
					Glyph glyph;
					if (readers[i]->Read(a_code, glyph)) {
						a_glyph = std::move(glyph);
						return true;
					}
				}
				return false;
			}

		private:
			const Script&                          script;
			std::array<std::unique_ptr<Reader>, 5> readers;  // made when first needed
		};
	}

	const Typeset::Font* Get(const std::string& a_language)
	{
		static std::map<std::string_view, std::shared_ptr<Chain>> chains;
		static std::map<std::string_view, Typeset::Font>          fonts;

		const auto chain = [](const Script& a_script) {
			auto& made = chains[a_script.language];
			if (!made) {
				made = std::make_shared<Chain>(a_script);
			}
			return made;
		};
		const auto& own = ScriptOf(a_language);
		const auto [at, fresh] = fonts.try_emplace(own.language);
		if (fresh) {
			at->second.read = [&own, chain](char32_t a_code, Glyph& a_glyph) {
				if (chain(own)->Read(a_code, a_glyph)) {
					return true;
				}
				// (a name in letters of another language: better in some font than not there)
				return std::ranges::any_of(kScripts, [&](const Script& a_script) { return &a_script != &own && chain(a_script)->Read(a_code, a_glyph); });
			};
		}
		return &at->second;
	}

	const Typeset::Font* For(std::u32string_view a_text, std::string a_language)
	{
		std::ranges::transform(a_language, a_language.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
		// common letters only the one or the other way of writing Chinese has
		constexpr auto kSimplified = U"\u8FD9\u4EEC\u6765\u65F6\u4E3A\u8BF4\u5BF9\u4F1A\u8FC7\u53D1\u540E\u8FD8\u95E8\u95F4\u4E2A\u6CA1\u89C1\u8BA9\u4ECE\u4E0E"sv;
		constexpr auto kTraditional = U"\u9019\u5011\u4F86\u6642\u70BA\u8AAA\u5C0D\u6703\u904E\u767C\u5F8C\u9084\u9580\u9593\u500B\u6C92\u898B\u8B93\u5F9E\u8207"sv;

		std::size_t kana = 0, hangul = 0, han = 0, simplified = 0, traditional = 0;
		for (const auto c : a_text) {
			kana += c >= 0x3041 && c <= 0x30FA ? 1 : 0;
			hangul += c >= 0xAC00 && c <= 0xD7A3 ? 1 : 0;
			if (c >= 0x4E00 && c <= 0x9FFF) {
				++han;
				simplified += kSimplified.contains(c) ? 1 : 0;
				traditional += kTraditional.contains(c) ? 1 : 0;
			}
		}
		if (hangul > kana && hangul >= han) {
			return Get("korean");
		}
		if (kana > 0) {
			return Get("japanese");
		}
		if (han > 0 && a_language != "japanese" && a_language != "korean") {
			return Get(simplified > traditional || (simplified == traditional && a_language != "chinese") ? "chinese_simplified" : "chinese");
		}
		return Get(a_language);
	}
}
