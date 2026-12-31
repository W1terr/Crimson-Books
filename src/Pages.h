#pragma once

#include "Strips.h"

// The pages of the book in the hands as textures: its text set by Typeset over the model's own paper. Set and drawn on a
// worker thread, given to the graphics card there too; the main thread only asks and shows. Nothing of the game's Book Menu
// is used, and a page once drawn never changes: no text that goes missing.
namespace Pages
{
	// where the text goes on the page's texture (the model's "PageText" shape says it)
	struct Area
	{
		float u{ 0.0f };
		float v{ 0.0f };
		float width{ 1.0f };
		float height{ 1.0f };
	};

	struct Book
	{
		std::string name;   // for the log
		std::string text;   // the game's, its tags for names already replaced
		std::string paper;  // the page's texture file
		bool        note{ false };
		Area        area;
	};

	using Hint = Strips::Hint;
	using Key = Strips::Key;
	struct Strip
	{
		void* view{ nullptr };  // ID3D11ShaderResourceView
		int   width{ 0 };
		int   height{ 0 };
	};

	void Install();  // data loaded: the worker starts and reads the game's fonts
	void Tick();     // once a frame, main thread: finished pictures come in, old ones are freed

	void Open(Book a_book);
	void Close();
	bool Ready();  // the text is set
	int  Count();  // pages with text (at least 1; 0: not set yet)

	// The page as a texture (a_page outside the book: the bare paper); nullptr while it is being drawn (call it again). A page
	// asked for in the last frames is kept.
	RE::NiSourceTexture* Show(int a_page);

	// A picture of the game's whose points go one after the other when the alpha test's threshold rises (Dissolve.h; what is
	// below a_cutout is gone from the start). nullptr while it is being made, or if it can't be read. Asked for every frame it is
	// kept. Close() ends these too.
	RE::NiSourceTexture* Dissolving(const std::string& a_picture, int a_cutout);

	// the hints as one strip, a_size pixels the letters' height, broken into lines at a_width; shown once drawn
	void  SetHints(const std::vector<Hint>& a_hints, float a_size, int a_width);
	Strip Hints();  // any thread

	std::string Problem();  // for the menu ("" = none)
}
