#include "FieldOfView.h"

#include "Hook.h"

namespace FieldOfView
{
	namespace
	{
		constexpr float kHalfRadians = 0.5f * 3.14159265f / 180.0f;
		constexpr float kWide = 16.0f / 9.0f;
		constexpr float kSmallestHalf = 0.02f;  // (about 4 degrees across)
		constexpr float kNearest = 15.0f;       // the game's own near plane: the hands never come closer while reading
		constexpr float kLargestHalf = 1.6f;    // (about 140)

		// the function that sets a camera's frustum from a field of view (SE 69273 / AE 70643; Improved Camera hooks it for
		// the near plane)
		using SetView_t = void(RE::NiCamera*, float, float, float, std::uint32_t, std::uint32_t, std::uint8_t, std::uint8_t, float);
		SetView_t* setView{ nullptr };

		// The world's camera, looked up in the player's update (nullptr: no world yet). Never from the detour: the game sets up
		// its cameras while it starts, before there is a world to ask for one, and asking then crashes.
		RE::NiCamera* worldCamera{ nullptr };

		// the game's last call for a camera
		struct Call
		{
			RE::NiCamera* camera{ nullptr };
			float         fov{ 0.0f };
			float         nearPlane{ 0.0f };
			float         farPlane{ 0.0f };
			std::uint32_t width{ 0 };
			std::uint32_t height{ 0 };
			std::uint8_t  unk7{ 0 };
			std::uint8_t  unk8{ 0 };
			float         unk9{ 0.0f };
		};
		std::array<Call, 8> recent{};  // the last cameras it was called for (which one is the world's shows later)
		std::size_t         nextRecent{ 0 };
		Call last;  // ... the world's
		bool known{ false };
		int  calls{ 0 };
		int  callsSeen{ 0 };
		int  without{ 0 };  // player updates since the last call
		bool ours{ false };
		bool warned{ false };

		WantedFn wanted{ nullptr };
		// half the screen's height at distance 1 = this times the tangent of half the angle the function gets (the game:
		// degrees across a 16:9 screen); measured after every call
		float factor{ 1.0f / kWide };

		float HalfAngle(float a_fov) { return a_fov < 4.0f ? a_fov * 0.5f : a_fov * kHalfRadians; }  // (radians, should it take those)

		// the frustum's half height at distance 1
		float HalfHeight(const RE::NiCamera* a_camera)
		{
			const auto& frustum = a_camera->GetRuntimeData2().viewFrustum;
			return std::abs(frustum.fTop - frustum.fBottom) * 0.5f;
		}

		void Measure(const RE::NiCamera* a_camera, float a_fov)
		{
			const float half = std::tan(HalfAngle(a_fov));
			const float now = half > 0.0f ? HalfHeight(a_camera) / half : 0.0f;
			if (now > 0.2f && now < 1.5f) {
				factor = now;
				return;
			}
			factor = 1.0f / kWide;
			if (!warned) {
				warned = true;
				logs::warn("The camera's field of view can't be measured (asked {:.2f}, half height {:.4f}): taken as degrees across 16:9", a_fov,
					HalfHeight(a_camera));
			}
		}

		void Set(RE::NiCamera* a_camera, const Call& a_call)
		{
			float fov = a_call.fov;
			ours = false;
			if (wanted && fov > 0.0f) {
				const auto  camera = RE::PlayerCamera::GetSingleton();
				const float game = factor * std::tan(HalfAngle(fov));
				const float across = factor > 0.4f && factor < 0.8f ? factor : 1.0f / kWide;
				const float own = camera ? across * std::tan(HalfAngle(camera->GetRuntimeData2().worldFOV)) : game;
				if (const auto want = wanted(game, own > kSmallestHalf ? own : game)) {
					const float half = std::atan(std::clamp(*want, kSmallestHalf, kLargestHalf) / factor);
					fov = fov < 4.0f ? half * 2.0f : half / kHalfRadians;
					ours = true;
				}
			}
			// (some set the game to leave out more of what is close: the hands would be cut)
			setView(a_camera, fov, ours ? std::min(a_call.nearPlane, kNearest) : a_call.nearPlane, a_call.farPlane, a_call.width, a_call.height, a_call.unk7, a_call.unk8, a_call.unk9);
			Measure(a_camera, fov);
		}

		void Remember(const Call& a_call)
		{
			auto entry = std::ranges::find(recent, a_call.camera, &Call::camera);
			if (entry == recent.end()) {
				entry = recent.begin() + static_cast<std::ptrdiff_t>(nextRecent);
				nextRecent = (nextRecent + 1) % recent.size();
			}
			*entry = a_call;
		}

		// the world's camera of now, and what the game last gave it
		void LookUp(bool a_inWorld)
		{
			const auto camera = a_inWorld ? RE::Main::WorldRootCamera() : nullptr;
			if (camera == worldCamera) {
				return;
			}
			if (worldCamera && known) {
				Remember(last);
			}
			worldCamera = camera;
			const auto entry = std::ranges::find(recent, camera, &Call::camera);
			known = camera && entry != recent.end();
			if (known) {
				last = *entry;
			}
		}

		void SetViewDetour(RE::NiCamera* a_camera, float a_fov, float a_near, float a_far, std::uint32_t a_width, std::uint32_t a_height, std::uint8_t a_unk7,
			std::uint8_t a_unk8, float a_unk9)
		{
			const Call call{ a_camera, a_fov, a_near, a_far, a_width, a_height, a_unk7, a_unk8, a_unk9 };
			if (!a_camera || a_camera != worldCamera) {
				if (a_camera) {
					Remember(call);
				}
				return setView(a_camera, a_fov, a_near, a_far, a_width, a_height, a_unk7, a_unk8, a_unk9);
			}
			last = call;
			known = true;
			++calls;
			Set(a_camera, last);
		}
	}

	void Install(WantedFn a_wanted)
	{
		if (REL::Module::IsVR()) {
			return;  // (the headset has its own)
		}
		wanted = a_wanted;
		Hook::Attach(setView, &SetViewDetour, REL::RelocationID(69273, 70643), "the camera's field of view");
	}

	void Update(bool a_inWorld)
	{
		if (!setView) {
			return;
		}
		LookUp(a_inWorld);
		if (!worldCamera) {
			return;
		}
		if (calls != callsSeen) {
			callsSeen = calls;
			without = 0;
			return;
		}
		if (++without < 2 || !known) {
			return;
		}
		// the game only sets it when it changes: while reading it's set here, and once more to give it back
		if (ours || (wanted && wanted(factor, factor))) {
			if (without == 2) {
				logs::debug("The game didn't set the camera's field of view for two frames: set here");
			}
			Set(worldCamera, last);
		}
	}

	float ToHalfHeight(float a_degrees) { return std::tan(a_degrees * kHalfRadians) / kWide; }
	float ToDegrees(float a_halfHeight) { return std::atan(a_halfHeight * kWide) / kHalfRadians; }

	float Shown()
	{
		return worldCamera ? ToDegrees(HalfHeight(worldCamera)) : 0.0f;
	}
}
