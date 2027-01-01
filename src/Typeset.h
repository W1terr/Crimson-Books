#pragma once

#include "Picture.h"

// Our own page setter: a book's text (the game's HTML) laid out in the game's own fonts and drawn into plain pixels.
// Nothing in here touches the game; all of it runs on one worker thread (Pages.cpp).
namespace Typeset
{
	using File = std::vector<std::uint8_t>;
	// a file of the Data folder or its archives ("Interface\\fonts_en.swf"); empty if there is none
	using ReadFile = std::function<File(const std::string&)>;

	struct Canvas
	{
		int                        width{ 0 };
		int                        height{ 0 };
		std::vector<std::uint32_t> pixels;  // R, G, B, A from the low byte
		bool                       paper{ false };  // its alpha isn't how much it covers: drawn over as if it covered all

		void Make(int a_width, int a_height, std::uint32_t a_color);
	};

	struct Point
	{
		float x{ 0.0f };
		float y{ 0.0f };
	};

	struct Glyph
	{
		std::vector<std::array<Point, 2>> edges;  // closed outlines in straight pieces, 1 = the font size, y down from the baseline
		float                             advance{ 0.0f };
	};

	// a font of a .swf file
	class Font
	{
	public:
		std::string name;
		bool        bold{ false };
		bool        italic{ false };
		float       ascent{ 1.0f };
		float       descent{ 0.25f };

		// a font that isn't out of a .swf: gives a character's glyph (false: it has none)
		std::function<bool(char32_t, Glyph&)> read;

		const Glyph* Find(char32_t a_code) const;

	private:
		friend class Fonts;
		std::shared_ptr<File>                       file;
		std::size_t                                 shapes{ 0 };  // where the glyphs' offsets count from
		float                                       unit{ 1024.0f };
		std::vector<std::uint32_t>                  offsets;
		std::vector<float>                          advances;
		std::unordered_map<char32_t, std::uint32_t> codes;
		mutable std::unordered_map<std::uint32_t, Glyph> glyphs;  // read when first used
		mutable std::unordered_map<char32_t, std::optional<Glyph>> letters;  // ... of a font with read
	};

	// a character drawn: some other font may have it where the wanted one doesn't
	struct Letter
	{
		const Font*  font{ nullptr };
		const Glyph* glyph{ nullptr };
	};

	class Fonts
	{
	public:
		// the game's font list (Interface\FontConfig.txt, or its language's: FontConfig_ja.txt); what is wrong with it goes to a_warn
		void Load(const ReadFile& a_read, const std::string& a_language, const std::function<void(const std::string&)>& a_warn);
		bool Empty() const { return fonts.empty(); }
		std::size_t Count() const { return fonts.size(); }

		// "$HandwrittenFont" or a font's own name (nullptr if there is no font at all)
		const Font* Find(std::string_view a_name, bool a_bold = false) const;
		Letter      FindLetter(const Font* a_font, char32_t a_code) const;

		const Font* other{ nullptr };  // for letters no font of the game has

	private:
		const Glyph* Marked(const Font& a_font, char32_t a_code) const;

		mutable std::map<std::pair<const Font*, char32_t>, std::optional<Glyph>> marked;  // letters put together
		void                                                          ReadList(const File& a_list, const ReadFile& a_read, const std::function<void(const std::string&)>& a_warn);
		void                                                          ReadLibrary(const std::string& a_path, File a_file, const std::function<void(const std::string&)>& a_warn);
		bool                                                          Has(std::string_view a_name) const;  // it leads to a font that was read
		std::vector<std::unique_ptr<Font>>                            fonts;
		std::map<std::string, std::pair<std::string, std::string>>    names;  // lower case: "$font" -> the font's name, style
	};

	// UTF-8 where it is valid (a few bytes that aren't don't matter), else the old code page of the language
	std::u32string Decode(std::string_view a_text, const std::string& a_language);

	struct Page
	{
		struct Mark
		{
			Letter        letter;
			float         x{ 0.0f };
			float         y{ 0.0f };  // the baseline
			float         size{ 0.0f };
			std::uint32_t color{ 0xFF000000 };
			bool          bold{ false };
			bool          italic{ false };
		};
		struct Rule
		{
			float         x{ 0.0f }, y{ 0.0f }, width{ 0.0f }, height{ 0.0f };
			std::uint32_t color{ 0xFF000000 };
		};
		struct Plate
		{
			std::shared_ptr<const Picture::Image> image;
			float                                 x{ 0.0f }, y{ 0.0f }, width{ 0.0f }, height{ 0.0f };
		};
		std::vector<Mark>  marks;
		std::vector<Rule>  rules;
		std::vector<Plate> plates;

		bool Empty() const { return marks.empty() && plates.empty(); }
	};

	struct Setting
	{
		float       width{ 300.0f };   // of the text field, in the book menu's units
		float       height{ 475.0f };  // a page's
		float       left{ 0.0f };      // the text moves right by it
		float       top{ 0.0f };       // the first line moves down by it
		std::string font{ "$SkyrimBooks" };
		float       size{ 22.0f };
		std::uint32_t color{ 0xFF000000 };  // R, G, B, A from the low byte
	};

	using LoadImage = std::function<std::shared_ptr<const Picture::Image>(const std::string&)>;

	// a_text as the game has it (the tags for names already replaced)
	std::vector<Page> SetPages(std::u32string_view a_text, const Setting& a_setting, const Fonts& a_fonts, const LoadImage& a_load);

	// the page's units times a_scale, from a_x / a_y on
	void Draw(Canvas& a_canvas, const Page& a_page, float a_x, float a_y, float a_scale);
	void Draw(Canvas& a_canvas, const Glyph& a_glyph, float a_x, float a_y, float a_size, std::uint32_t a_color, bool a_italic = false);

	// a picture put into a place of any size; its see-through pixels' own color doesn't show at the edges
	void Draw(Canvas& a_canvas, const Picture::Image& a_image, float a_x, float a_y, float a_width, float a_height);

	// one line of text
	float Width(const Fonts& a_fonts, const Font* a_font, std::u32string_view a_text, float a_size);
	void  DrawLine(Canvas& a_canvas, const Fonts& a_fonts, const Font* a_font, std::u32string_view a_text, float a_x, float a_y, float a_size, std::uint32_t a_color);
}
