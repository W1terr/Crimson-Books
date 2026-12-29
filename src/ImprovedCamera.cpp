#include "ImprovedCamera.h"


#include <Windows.h>

namespace ImprovedCamera
{
	namespace
	{
		constexpr float kHidden = 0.87f;    // its glide takes 0.8 s
		constexpr float kFadeIn = 0.25f;
		constexpr float kLookedAt = 0.4f;   // for the log: where the head is in the middle of the glide
		constexpr float kSwitched = 0.1f;   // by then the game is in 1st person

		struct State
		{
			bool                                     on{ false };
			float                                    time{ 0.0f };
			RE::NiPointer<RE::NiAVObject>            body;
			std::vector<RE::NiPointer<RE::NiAVObject>> hidden;
			std::optional<RE::NiPoint3>              early;  // the head seen from the camera
		};
		State state;

		RE::NiNode* Body()
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto root = player ? player->Get3D(false) : nullptr;
			return root ? root->AsNode() : nullptr;
		}

		// The parts, not the body itself: Improved Camera shows that one again every frame. (Again and again: something may be
		// put on meanwhile.)
		void Hide(RE::NiNode* a_body)
		{
			for (const auto& child : a_body->GetChildren()) {
				if (child && !child->GetAppCulled()) {
					child->SetAppCulled(true);
					if (std::ranges::find(state.hidden, child) == state.hidden.end()) {
						state.hidden.push_back(child);
					}
				}
			}
		}

		void ShowParts()
		{
			for (const auto& part : state.hidden) {
				part->SetAppCulled(false);
			}
			state.hidden.clear();
		}

		void Fade(RE::NiAVObject* a_body, float a_amount)
		{
			if (const auto fade = a_body ? a_body->AsFadeNode() : nullptr) {
				fade->GetRuntimeData().currentFade = a_amount;
			}
		}

		// right, ahead and up, as the body stands
		std::optional<RE::NiPoint3> HeadFromCamera(RE::NiAVObject* a_body)
		{
			const auto head = a_body->GetObjectByName("NPC Head [Head]");
			const auto camera = RE::Main::WorldRootCamera();
			if (!head || !camera) {
				return std::nullopt;
			}
			return a_body->world.rotate.Transpose() * (head->world.translate - camera->world.translate);
		}
	}

	bool Loaded()
	{
		static const bool loaded = GetModuleHandleW(L"ImprovedCameraSE.dll") != nullptr;
		return loaded;
	}

	void ShowBody()
	{
		if (!state.on) {
			return;
		}
		ShowParts();
		Fade(state.body.get(), 1.0f);
		state = {};
	}

	void WentFirst()
	{
		ShowBody();
		const auto body = Loaded() ? Body() : nullptr;
		if (!body) {
			return;
		}
		state.on = true;
		state.body.reset(body);
		Hide(body);
	}

	void Tick(float a_delta)
	{
		if (!state.on) {
			return;
		}
		const float before = std::exchange(state.time, state.time + a_delta);
		const auto  body = Body();
		const auto  camera = RE::PlayerCamera::GetSingleton();
		if (body != state.body.get() || (state.time > kSwitched && !(camera && camera->IsInFirstPerson()))) {
			ShowBody();  // (another body, or 3rd person again)
			return;
		}
		if (state.time < kHidden) {
			Hide(body);
			if (before < kLookedAt && state.time >= kLookedAt) {
				state.early = HeadFromCamera(body);
			}
			return;
		}
		if (before < kHidden) {
			const auto was = state.early.value_or(RE::NiPoint3{});
			const auto now = HeadFromCamera(body).value_or(RE::NiPoint3{});
			logs::debug("Improved Camera shows the body again: the head is {:.0f} {:.0f} {:.0f} from the camera now, {:.0f} {:.0f} {:.0f} while it glided ({} parts weren't drawn)",
				now.x, now.y, now.z, was.x, was.y, was.z, state.hidden.size());
			ShowParts();
		}
		const float shown = std::clamp((state.time - kHidden) / kFadeIn, 0.0f, 1.0f);
		Fade(body, shown);
		if (shown >= 1.0f) {
			state = {};
		}
	}
}
