#include "Pages.h"

#include "ConvenientReading.h"
#include "Dissolve.h"
#include "Lang.h"
#include "Settings.h"
#include "SystemFont.h"

#include "Picture.h"
#include "Strips.h"
#include "Typeset.h"

namespace Pages
{
	namespace
	{
		using RendererData = RE::NiTexture::RendererData;
		namespace W = REX::W32;

		constexpr int kSlots = 8;       // pictures at once (a turning page shows four, the next two and the last two wait)
		constexpr int kSide = 1536;     // pixels
		constexpr int kFreeAfter = 10;  // frames an old picture is still kept (a frame being drawn may have it)
		constexpr int kPinned = 4;      // frames a page asked for isn't given up
		constexpr int kNoPage = INT_MIN;
		constexpr int kDissolving = -1000;  // ... and down from there: the pictures of a book that falls apart
		constexpr int kDissolveSide = 2048;

		struct Gpu
		{
			W::ID3D11Texture2D*          texture{ nullptr };
			W::ID3D11ShaderResourceView* view{ nullptr };
		};

		// what the worker has of the open book
		struct Laid
		{
			Book                                  book;
			std::vector<Typeset::Page>            pages;
			std::shared_ptr<const Typeset::Canvas> paper;
			bool                                  srgb{ false };
		};

		struct Slot
		{
			RE::NiPointer<RE::NiTexture> holder;
			RendererData*                data{ nullptr };
			Gpu                          gpu;
			int                          page{ kNoPage };
			bool                         ready{ false };
			std::uint64_t                used{ 0 };
		};

		struct Done
		{
			std::uint32_t book{ 0 };
			int           slot{ -1 };  // -1: the hints
			int           page{ 0 };
			Gpu           gpu;
			int           width{ 0 };
			int           height{ 0 };
		};

		// (never destroyed: the worker may still run when the game quits)
		struct Shared
		{
			std::mutex                        lock;
			std::condition_variable           wake;
			std::deque<std::function<void()>> jobs;
			std::vector<Done>                 done;
			std::string                       problem;
			Strip                             strip;
		};
		Shared& shared = *new Shared;

		// the game's side (the body is posed on other threads than the player's update)
		std::recursive_mutex              slotLock;
		std::array<Slot, kSlots>          slots;
		std::vector<std::pair<Gpu, int>>  old;
		Gpu                               stripGpu;
		std::vector<Hint>                 hintsAsked;
		const char*                       hintLanguage = nullptr;
		float                             hintSize{ 0.0f };
		int                               hintWidth{ 0 };
		std::vector<std::string>          dissolving;
		std::uint64_t                     frame{ 0 };
		bool                              started{ false };
		std::atomic<std::uint32_t>        current{ 0 };  // the open book's number
		std::atomic<std::uint32_t>        laidBook{ 0 };
		std::atomic<int>                  laidCount{ 0 };

		// the worker's
		Typeset::Fonts                          fonts;
		std::string                             language;
		std::shared_ptr<Laid>                   laid;
		std::string                             paperPath;
		std::shared_ptr<const Typeset::Canvas>  paper;
		bool                                    paperSrgb{ false };

		Typeset::File ReadGameFile(const std::string& a_path)
		{
			RE::BSResourceNiBinaryStream stream(a_path);
			if (!stream.good() || !stream.stream) {
				return {};
			}
			const std::uint32_t size = stream.stream->totalSize;
			if (size == 0 || size > (256u << 20)) {
				return {};
			}
			Typeset::File bytes(size);
			return stream.read(reinterpret_cast<char*>(bytes.data()), size) ? bytes : Typeset::File{};
		}

		// "data\Textures/x.dds", "Clutter\x.dds" -> "textures\x.dds"
		std::string TexturePath(std::string a_path)
		{
			std::ranges::transform(a_path, a_path.begin(), [](char c) { return c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
			const auto at = a_path.rfind("textures\\");
			return at == std::string::npos ? "textures\\" + a_path.substr(std::min(a_path.find_first_not_of('\\'), a_path.size())) : a_path.substr(at);
		}

		void Push(std::function<void()> a_job, bool a_first = false)
		{
			{
				std::scoped_lock guard(shared.lock);
				a_first ? shared.jobs.push_front(std::move(a_job)) : shared.jobs.push_back(std::move(a_job));
			}
			shared.wake.notify_one();
		}

		// ---- the worker

		void Work()
		{
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
			for (;;) {
				std::function<void()> job;
				{
					std::unique_lock guard(shared.lock);
					shared.wake.wait(guard, [] { return !shared.jobs.empty(); });
					job = std::move(shared.jobs.front());
					shared.jobs.pop_front();
				}
				try {
					job();
				} catch (const std::exception& error) {
					logs::error("Pages: {}", error.what());
				}
			}
		}

		void ReadFonts()
		{
			const auto  from = std::chrono::steady_clock::now();
			auto* const setting = RE::GetINISetting("sLanguage:General");
			language = setting && setting->GetType() == RE::Setting::Type::kString && setting->GetString() ? setting->GetString() : "english";
			fonts.Load(ReadGameFile, language, [](const std::string& a_warning) { logs::info("Fonts: {}", a_warning); });
			logs::info("Pages: {} fonts of the game read in {} ms (language {})", fonts.Count(),
				std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count(), language);
			if (fonts.Empty()) {
				std::scoped_lock guard(shared.lock);
				shared.problem = "The game's fonts couldn't be read: pages stay empty.";
			}
		}

		// the paper as big as the pages
		void ReadPaper(const std::string& a_path)
		{
			if (paper && a_path == paperPath) {
				return;
			}
			auto canvas = std::make_shared<Typeset::Canvas>();
			canvas->Make(kSide, kSide, 0xFF9CC0D2);
			canvas->paper = true;
			paperSrgb = false;
			paperPath = a_path;
			try {
				const auto file = ReadGameFile(a_path);
				if (file.empty()) {
					throw std::runtime_error("not found");
				}
				const auto image = Picture::Read(file, kSide);
				for (int y = 0; y < kSide; ++y) {
					for (int x = 0; x < kSide; ++x) {
						const auto color = image.At((static_cast<float>(x) + 0.5f) / kSide, (static_cast<float>(y) + 0.5f) / kSide);
						canvas->pixels[static_cast<std::size_t>(y) * kSide + static_cast<std::size_t>(x)] = static_cast<std::uint32_t>(color[0] + 0.5f) |
							static_cast<std::uint32_t>(color[1] + 0.5f) << 8 | static_cast<std::uint32_t>(color[2] + 0.5f) << 16 | static_cast<std::uint32_t>(color[3] + 0.5f) << 24;
					}
				}
				paperSrgb = image.srgb;
				logs::debug("Pages: the paper is {} ({}x{}{})", a_path, image.width, image.height, image.srgb ? ", sRGB" : "");
			} catch (const std::exception& error) {
				logs::warn("Pages: the paper {} can't be read ({}): plain paper instead", a_path, error.what());
			}
			paper = canvas;
		}

		std::shared_ptr<const Picture::Image> ReadImage(const std::string& a_path)
		{
			const auto path = TexturePath(a_path);
			try {
				const auto file = ReadGameFile(path);
				if (file.empty()) {
					throw std::runtime_error("not found");
				}
				return std::make_shared<const Picture::Image>(Picture::Read(file, 100000));
			} catch (const std::exception& error) {
				logs::warn("Pages: the picture {} can't be read ({})", path, error.what());
				return nullptr;
			}
		}

		void SetText(std::uint32_t a_number, Book a_book)
		{
			if (a_number != current) {
				return;
			}
			const auto from = std::chrono::steady_clock::now();
			auto       next = std::make_shared<Laid>();
			next->book = std::move(a_book);
			Typeset::Setting setting;
			if (next->book.note) {
				// (as the game's own note page: wider, a little in from the corner)
				setting.width = 400.0f;
				setting.left = 20.0f;
				setting.top = 10.0f;
			}
			if (Settings::One(&Settings::Values::convenientReading)) {
				if (const auto look = ConvenientReading::Read()) {
					setting.size = next->book.note ? look->note : look->book;
					setting.color = look->ink;
					logs::debug("Pages: font size {} and ink of Convenient Reading UI", setting.size);
				}
			}
			const auto text = Typeset::Decode(next->book.text, language);
			fonts.other = SystemFont::For(text, language);
			next->pages = Typeset::SetPages(text, setting, fonts, ReadImage);
			if (next->book.note) {
				while (next->pages.size() > 1 && next->pages.front().Empty()) {
					next->pages.erase(next->pages.begin());
				}
			}
			ReadPaper(TexturePath(next->book.paper));
			next->paper = paper;
			next->srgb = paperSrgb;
			laid = next;
			std::size_t letters = 0;
			std::size_t others = 0;
			for (const auto& page : next->pages) {
				letters += page.marks.size();
				others += static_cast<std::size_t>(std::ranges::count_if(page.marks, [](const auto& a_mark) { return a_mark.letter.font == fonts.other; }));
			}
			if (others > 0) {
				logs::info("Pages: {} of the letters aren't in the game's fonts, they are in Windows' own", others);
			}
			logs::info("Pages: {} set in {} ms: {} pages, {} letters", next->book.name,
				std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count(), next->pages.size(), letters);
			laidCount = static_cast<int>(next->pages.size());
			laidBook = a_number;
		}

		// the picture with all its smaller sizes, on the graphics card
		Gpu Upload(const Typeset::Canvas& a_canvas, bool a_mips, bool a_srgb)
		{
			Gpu        gpu;
			const auto renderer = RE::BSGraphics::Renderer::GetSingleton();
			const auto device = renderer ? renderer->GetRuntimeData().forwarder : nullptr;
			if (!device) {
				return gpu;
			}
			std::vector<std::vector<std::uint32_t>> smaller;
			std::vector<W::D3D11_SUBRESOURCE_DATA>  data;
			int                                     width = a_canvas.width;
			int                                     height = a_canvas.height;
			const auto                              add = [&](const std::vector<std::uint32_t>& a_pixels) {
				W::D3D11_SUBRESOURCE_DATA level{};
				level.sysMem = a_pixels.data();
				level.sysMemPitch = static_cast<std::uint32_t>(width) * 4;
				data.push_back(level);
			};
			add(a_canvas.pixels);
			smaller.reserve(16);
			const auto* last = &a_canvas.pixels;
			while (a_mips && width > 1 && height > 1) {
				const int                  half = width / 2;
				const int                  low = height / 2;
				std::vector<std::uint32_t> pixels(static_cast<std::size_t>(half) * static_cast<std::size_t>(low));
				for (int y = 0; y < low; ++y) {
					const auto* a = last->data() + static_cast<std::size_t>(y) * 2 * static_cast<std::size_t>(width);
					const auto* b = a + width;
					auto*       to = pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(half);
					for (int x = 0; x < half; ++x) {
						const std::array<std::uint32_t, 4> four{ a[x * 2], a[x * 2 + 1], b[x * 2], b[x * 2 + 1] };
						std::uint32_t                      even = 0x00020002;
						std::uint32_t                      odd = 0x00020002;
						for (const auto pixel : four) {
							even += pixel & 0x00FF00FF;
							odd += pixel >> 8 & 0x00FF00FF;
						}
						to[x] = (even >> 2 & 0x00FF00FF) | (odd >> 2 & 0x00FF00FF) << 8;
					}
				}
				width = half;
				height = low;
				smaller.push_back(std::move(pixels));
				last = &smaller.back();
				add(*last);
			}
			W::D3D11_TEXTURE2D_DESC desc{};
			desc.width = static_cast<std::uint32_t>(a_canvas.width);
			desc.height = static_cast<std::uint32_t>(a_canvas.height);
			desc.mipLevels = static_cast<std::uint32_t>(data.size());
			desc.arraySize = 1;
			desc.format = a_srgb ? W::DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : W::DXGI_FORMAT_R8G8B8A8_UNORM;
			desc.sampleDesc.count = 1;
			desc.usage = W::D3D11_USAGE_IMMUTABLE;
			desc.bindFlags = W::D3D11_BIND_SHADER_RESOURCE;
			if (device->CreateTexture2D(&desc, data.data(), &gpu.texture) < 0 || !gpu.texture) {
				logs::error("Pages: the graphics card didn't take a {}x{} picture", desc.width, desc.height);
				return {};
			}
			if (device->CreateShaderResourceView(gpu.texture, nullptr, &gpu.view) < 0 || !gpu.view) {
				gpu.texture->Release();
				return {};
			}
			return gpu;
		}

		void DrawPage(std::uint32_t a_number, int a_slot, int a_page)
		{
			if (a_number != current || !laid) {
				return;
			}
			auto        canvas = *laid->paper;
			const auto& area = laid->book.area;
			if (a_page >= 0 && a_page < static_cast<int>(laid->pages.size())) {
				// (the game's page is 475 high; a book's text is 300 wide, in the middle of its place)
				const float scale = area.height * kSide / 475.0f;
				const float left = laid->book.note ? 0.0f : std::max(0.0f, (area.width * kSide - 300.0f * scale) * 0.5f);
				Typeset::Draw(canvas, laid->pages[static_cast<std::size_t>(a_page)], area.u * kSide + left, area.v * kSide, scale);
			}
			Done done{ a_number, a_slot, a_page, Upload(canvas, true, laid->srgb), kSide, kSide };
			std::scoped_lock guard(shared.lock);
			shared.done.push_back(done);
		}

		void DrawDissolving(std::uint32_t a_number, int a_slot, int a_page, const std::string& a_picture, int a_cutout)
		{
			if (a_number != current) {
				return;
			}
			Done done{ a_number, a_slot, a_page, {}, 0, 0 };
			try {
				const auto from = std::chrono::steady_clock::now();
				const auto file = ReadGameFile(TexturePath(a_picture));
				if (file.empty()) {
					throw std::runtime_error("not found");
				}
				const auto image = Picture::Read(file, 1024);
				done.width = std::min(image.width, kDissolveSide);
				done.height = std::max(image.height * done.width / std::max(image.width, 1), 1);
				Typeset::Canvas canvas;
				canvas.Make(done.width, done.height, 0);
				for (int y = 0; y < done.height; ++y) {
					const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(done.height);
					for (int x = 0; x < done.width; ++x) {
						const auto  at = static_cast<std::size_t>(y) * static_cast<std::size_t>(done.width) + static_cast<std::size_t>(x);
						const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(done.width);
						std::uint32_t color;
						if (done.width == image.width && done.height == image.height) {
							color = image.pixels[at];
						} else {
							const auto mixed = image.At(u, v);
							color = static_cast<std::uint32_t>(mixed[0] + 0.5f) | static_cast<std::uint32_t>(mixed[1] + 0.5f) << 8 | static_cast<std::uint32_t>(mixed[2] + 0.5f) << 16 |
							        static_cast<std::uint32_t>(mixed[3] + 0.5f) << 24;
						}
						const bool hole = static_cast<int>(color >> 24) < a_cutout;
						canvas.pixels[at] = (color & 0x00FFFFFF) | (hole ? 0u : static_cast<std::uint32_t>(Dissolve::At(u, v)) << 24);
					}
				}
				done.gpu = Upload(canvas, true, image.srgb);
				logs::debug("Pages: {} to fall apart, {}x{}, in {} ms", a_picture, done.width, done.height,
					std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count());
			} catch (const std::exception& error) {
				logs::warn("Pages: {} can't be read ({}): what it is on goes all at once", a_picture, error.what());
				return;
			}
			std::scoped_lock guard(shared.lock);
			shared.done.push_back(done);
		}

		// ---- the hints

		// The icons other mods' key prompts use too: the mod ImGui Icons, or whatever interface mod replaces its files. Each is
		// looked for once.
		std::shared_ptr<const Picture::Image> KeyIcon(const std::string& a_name)
		{
			static std::map<std::string, std::shared_ptr<const Picture::Image>> icons;
			const auto [at, fresh] = icons.try_emplace(a_name);
			if (fresh) {
				const auto path = std::format("Interface\\ImGuiIcons\\Icons\\{}.png", a_name);
				if (const auto file = ReadGameFile(path); file.empty()) {
					logs::info("Hints: no icon {}: a plain key instead", path);
				} else {
					try {
						at->second = std::make_shared<const Picture::Image>(Picture::Read(file, 100000));
						logs::debug("Hints: icon {} ({}x{})", path, at->second->width, at->second->height);
					} catch (const std::exception& error) {
						logs::warn("Hints: the icon {} can't be read ({})", path, error.what());
					}
				}
			}
			return at->second;
		}

		void DrawHints(const std::vector<Hint>& a_hints, float a_size, int a_width)
		{
			Done       done;
			const auto canvas = Strips::Draw(fonts, a_hints, KeyIcon, a_size, a_width,
				[](const std::string& a_text) { return std::string(Lang::T(a_text.c_str())); }, SystemFont::Get(Lang::Current().id));
			if (canvas.width > 0) {
				done.gpu = Upload(canvas, false, false);
				done.width = canvas.width;
				done.height = canvas.height;
			}
			std::scoped_lock guard(shared.lock);
			shared.done.push_back(done);
		}

		// ---- the main thread

		void GiveUp(Gpu& a_gpu)
		{
			if (a_gpu.texture || a_gpu.view) {
				old.emplace_back(a_gpu, kFreeAfter);
			}
			a_gpu = {};
		}

		// a texture of the game's kind for each slot (small files of ours: their own picture is never used)
		bool Hold(Slot& a_slot, int a_index)
		{
			if (a_slot.holder) {
				return true;
			}
			const auto                   path = std::format("textures\\CrimsonBooks\\PageText{}.dds", a_index);
			RE::NiPointer<RE::NiTexture> texture;
			RE::BSShaderManager::GetTexture(path.c_str(), true, texture, false);
			const auto  file = texture ? netimmerse_cast<RE::NiSourceTexture*>(texture.get()) : nullptr;
			std::string name = file && !file->name.empty() ? file->name.c_str() : "";
			std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (!file || name.find("crimsonbooks") == std::string::npos) {
				static bool said = false;
				if (!std::exchange(said, true)) {
					logs::error("Pages: {} not found (is the mod installed whole?)", path);
					std::scoped_lock guard(shared.lock);
					shared.problem = "The mod's textures are missing (textures\\CrimsonBooks): pages stay empty.";
				}
				return false;
			}
			a_slot.data = new RendererData(static_cast<std::uint16_t>(kSide), static_cast<std::uint16_t>(kSide));
			file->rendererTexture = reinterpret_cast<RE::BSGraphics::Texture*>(a_slot.data);
			a_slot.holder = texture;
			return true;
		}

		// The page's texture for the model. (Should the game have put the file's own picture back: a plain sheet without text.)
		RE::NiSourceTexture* Texture(Slot& a_slot)
		{
			const auto file = netimmerse_cast<RE::NiSourceTexture*>(a_slot.holder.get());
			const auto ours = reinterpret_cast<RE::BSGraphics::Texture*>(a_slot.data);
			if (file && file->rendererTexture != ours) {
				logs::warn("Pages: the game had put its own picture into the texture of page {}: ours again", a_slot.page + 1);
				file->rendererTexture = ours;
			}
			return file;
		}

		void Empty(Slot& a_slot)
		{
			GiveUp(a_slot.gpu);
			a_slot.ready = false;
			a_slot.page = kNoPage;
		}

		// the slot that has this, or a free one that is told to get it (a_draw: on the worker, for this slot)
		RE::NiSourceTexture* Get(int a_page, const std::function<void(int)>& a_draw)
		{
			Slot* oldest = nullptr;
			for (auto& slot : slots) {
				if (slot.page == a_page) {
					slot.used = frame;
					return slot.ready ? Texture(slot) : nullptr;
				}
				if (slot.page == kNoPage || slot.used + kPinned < frame) {
					if (!oldest || (slot.page == kNoPage && oldest->page != kNoPage) || (slot.page == kNoPage) == (oldest->page == kNoPage) && slot.used < oldest->used) {
						oldest = &slot;
					}
				}
			}
			if (!oldest) {
				return nullptr;
			}
			const int index = static_cast<int>(oldest - slots.data());
			if (!Hold(*oldest, index)) {
				return nullptr;
			}
			Empty(*oldest);
			oldest->page = a_page;
			oldest->used = frame;
			Push([a_draw, index] { a_draw(index); });
			return nullptr;
		}
	}

	void Install()
	{
		if (!std::exchange(started, true)) {
			std::thread(Work).detach();
			Push(ReadFonts);
		}
	}

	void Tick()
	{
		std::scoped_lock ours(slotLock);
		++frame;
		std::vector<Done> done;
		{
			std::scoped_lock guard(shared.lock);
			done.swap(shared.done);
		}
		for (auto& picture : done) {
			if (picture.slot < 0) {
				{
					std::scoped_lock guard(shared.lock);
					shared.strip = { picture.gpu.view, picture.width, picture.height };
				}
				GiveUp(stripGpu);
				stripGpu = picture.gpu;
				continue;
			}
			auto& slot = slots[static_cast<std::size_t>(picture.slot)];
			if (picture.book != current || slot.page != picture.page || !slot.data || !picture.gpu.view) {
				GiveUp(picture.gpu);
				continue;
			}
			GiveUp(slot.gpu);
			slot.gpu = picture.gpu;
			slot.data->texture = picture.gpu.texture;
			slot.data->resourceView = picture.gpu.view;
			slot.data->width = static_cast<std::uint16_t>(picture.width);
			slot.data->height = static_cast<std::uint16_t>(picture.height);
			slot.ready = true;
		}
		for (auto& [gpu, frames] : old) {
			if (--frames <= 0) {
				if (gpu.view) {
					gpu.view->Release();
				}
				if (gpu.texture) {
					gpu.texture->Release();
				}
			}
		}
		std::erase_if(old, [](const auto& a_old) { return a_old.second <= 0; });
	}

	void Open(Book a_book)
	{
		Close();
		const auto number = current.load();
		Push([number, book = std::move(a_book)]() mutable { SetText(number, std::move(book)); });
	}

	void Close()
	{
		std::scoped_lock ours(slotLock);
		++current;
		for (auto& slot : slots) {
			Empty(slot);
		}
		dissolving.clear();
		Push([] { laid.reset(); });
	}

	bool Ready() { return laidBook == current; }
	int  Count() { return Ready() ? laidCount.load() : 0; }

	RE::NiSourceTexture* Show(int a_page)
	{
		std::scoped_lock ours(slotLock);
		if (!Ready()) {
			return nullptr;
		}
		const int page = a_page < 0 || a_page >= laidCount ? -1 : a_page;
		return Get(page, [number = current.load(), page](int a_slot) { DrawPage(number, a_slot, page); });
	}

	RE::NiSourceTexture* Dissolving(const std::string& a_picture, int a_cutout)
	{
		std::scoped_lock ours(slotLock);
		const auto name = std::format("{}|{}", TexturePath(a_picture), a_cutout);
		const auto known = std::ranges::find(dissolving, name);
		const int  page = kDissolving - static_cast<int>(known - dissolving.begin());
		if (known == dissolving.end()) {
			dissolving.push_back(name);
		}
		return Get(page, [number = current.load(), page, a_picture, a_cutout](int a_slot) { DrawDissolving(number, a_slot, page, a_picture, a_cutout); });
	}

	void SetHints(const std::vector<Hint>& a_hints, float a_size, int a_width)
	{
		if (a_hints == hintsAsked && a_size == hintSize && a_width == hintWidth && hintLanguage == Lang::Current().id) {
			return;
		}
		hintsAsked = a_hints;
		hintSize = a_size;
		hintWidth = a_width;
		hintLanguage = Lang::Current().id;
		Push([a_hints, a_size, a_width] { DrawHints(a_hints, a_size, a_width); }, true);
	}

	Strip Hints()
	{
		std::scoped_lock guard(shared.lock);
		return shared.strip;
	}

	std::string Problem()
	{
		std::scoped_lock guard(shared.lock);
		return shared.problem;
	}
}
