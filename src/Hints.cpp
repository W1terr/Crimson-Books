#include "Hints.h"

#include "Settings.h"

#include <Windows.h>

namespace Hints
{
	namespace
	{
		constexpr float         kLetters = 0.0205f;  // of the screen's height
		constexpr float         kWidest = 0.8f;      // of its width
		constexpr float         kFadeIn = 0.4f;      // seconds
		constexpr float         kFadeOut = 0.2f;
		constexpr std::uint64_t kStale = 300;        // milliseconds

		std::atomic<float>         alpha{ 0.0f };
		std::atomic<std::uint64_t> told{ 0 };
		std::atomic<int>           unseen{ -1 };  // frames (-1: nobody ever drew them)
	}

	void Set(const std::vector<Pages::Hint>& a_hints)
	{
		const auto size = RE::BSGraphics::Renderer::GetScreenSize();
		const auto width = static_cast<float>(size.width);
		const auto height = static_cast<float>(size.height);
		if (width > 0.0f && height > 0.0f) {
			Pages::SetHints(a_hints, std::round(height * kLetters * Settings::Copy().hintSize), static_cast<int>(width * kWidest));
		}
	}

	void Fade(bool a_shown, float a_delta)
	{
		alpha = std::clamp(alpha + (a_shown ? a_delta / kFadeIn : -a_delta / kFadeOut), 0.0f, 1.0f);
		told = GetTickCount64();
	}

	void Hide() { alpha = 0.0f; }

	void Watch()
	{
		if (unseen >= 0) {
			unseen = 0;
		}
	}

	bool Lost() { return unseen >= 0 && ++unseen > 60; }
	void Seen() { unseen = 0; }

	float Alpha() { return GetTickCount64() - told.load() < kStale ? alpha.load() : 0.0f; }
}
