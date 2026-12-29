#include "Camera.h"

#include "SmoothCam.h"

namespace Camera
{
	using namespace MathUtil;

	namespace
	{
		AfterFn  after{ nullptr };
		LimitFn  limit{ nullptr };
		TargetFn target{ nullptr };

		struct State
		{
			bool      active{ false };
			bool      in{ false };
			Glide     blend;          // 0 = where the game had it, 1 = the target
			NiPoint3  start;
			NiMatrix3 startAxes;
			bool      fromHere{ false };  // starts from the 1st person view, which the game has just left
			bool      saved{ false };     // the camera as drawn right before we took it
			NiPoint3  savedPosition;
			NiMatrix3 savedAxes;
			bool      following{ false };  // on the way back: the game's camera, followed softly (see FollowLive)
			NiPoint3  followed;            // from the player
			NiMatrix3 followedAxes;
		};
		State state;
		float delta{ 0.0f };  // the last frame's length
		std::optional<float>     gamePitch;    // how far down the game's camera looks this frame
		std::optional<NiMatrix3> rootWritten;  // the camera root as ours was placed last

		float Blend() { return std::clamp(state.blend.x, 0.0f, 1.0f); }

		// the game's 1st person camera takes over: it is where ours was left, and eases into its own place
		struct Handing
		{
			bool        on{ false };
			Glide       blend;
			NiPoint3    from;  // from the player
			NiMatrix3   axes;
			bool        placed{ false };
			NiTransform live;     // the camera root as the game had it
			NiTransform written;  // ... and as we left it
			float       waited{ 0.0f };
		};
		Handing handing;

		// The camera as placed this frame, placed again at the end of the player's update: something later in the frame
		// (after every camera hook) rebuilt the camera from its nodes and undid ours, or, right after the hold, from
		// SmoothCam's nodes, which don't match what SmoothCam draws (Item Inspection 3.3)
		struct PlacedCamera
		{
			NiPoint3  position;
			NiMatrix3 axes;
			bool      set{ false };
		};
		PlacedCamera placedCamera;
		PlacedCamera lastPlaced;        // the camera ours placed last (the end of the fly-back)
		bool         fromFirst{ false };       // the game stays in its 1st person camera
		bool         lateCamera{ false };      // the camera is moved from ThirdPersonUpdateLate
		bool         lateOverOthers{ false };  // ... which runs after another mod's hook of the same function (SmoothCam)

		// After the hold the camera is where it was before, while SmoothCam's own camera is still off: it follows the
		// body, which held still meanwhile, and comes back by itself once the body moves again. Ours stays where it is
		// until SmoothCam's camera is back close to it, then eases the last bit into it (no zoom out and back in). It
		// eases in right away when the player moves or turns, and after kSettleMaxWait at the latest.
		constexpr float kSettleClose = 2.5f;
		constexpr float kSettleTurn = 0.03f;
		constexpr float kSettleMaxWait = 2.0f;
		constexpr float kSettleBlendTime = 0.6f;

		bool      settling{ false };
		bool      settleBlending{ false };
		float     settleWaited{ 0.0f };
		float     settleBlend{ 0.0f };
		NiPoint3  settleFrom;
		NiMatrix3 settleFromAxes;

		bool MoveInput()
		{
			const auto controls = RE::PlayerControls::GetSingleton();
			if (!controls) {
				return false;
			}
			const auto& move = controls->data.moveInputVec;
			return std::abs(move.x) > 0.1f || std::abs(move.y) > 0.1f;
		}

		// The rendered camera relative to the camera root it hangs from, from the nodes' own (local) transforms: their
		// world transforms can still be last frame's when the camera state just changed
		std::optional<NiTransform> CameraInRoot(const RE::NiAVObject* a_root, const RE::NiAVObject* a_camera)
		{
			NiTransform relative;
			auto        node = a_camera;
			for (int depth = 0; node && node != a_root; node = node->parent, ++depth) {
				if (depth == 8) {
					return std::nullopt;
				}
				relative = Combine(node->local, relative);
			}
			return node ? std::optional(relative) : std::nullopt;
		}

		// Puts the rendered camera at a position with the given axes, by moving the camera root it hangs from (the game
		// sets that root every frame, so this runs every frame after the camera state's update)
		void PlaceCamera(const NiPoint3& a_position, const NiMatrix3& a_axes)
		{
			const auto playerCamera = RE::PlayerCamera::GetSingleton();
			const auto root = playerCamera ? playerCamera->cameraRoot.get() : nullptr;
			const auto camera = RE::Main::WorldRootCamera();
			const auto relative = root && camera ? CameraInRoot(root, camera) : std::nullopt;
			if (!relative) {
				return;
			}
			NiTransform world;
			world.rotate = a_axes * relative->rotate.Transpose();
			world.scale = root->parent ? root->parent->world.scale * root->local.scale : root->local.scale;
			world.translate = a_position - world.rotate * relative->translate * world.scale;
			root->local = root->parent ? ToLocal(root->parent->world, world) : world;
			rootWritten = root->local.rotate;
			RE::NiUpdateData update{};
			root->Update(update);
		}

		// before ours is placed. (Should the root still be as we left it: that is ours, not the game's.)
		void ReadGamePitch()
		{
			gamePitch.reset();
			const auto playerCamera = RE::PlayerCamera::GetSingleton();
			const auto root = playerCamera ? playerCamera->cameraRoot.get() : nullptr;
			if (!root || (rootWritten && SameRotation(root->local.rotate, *rootWritten))) {
				return;
			}
			if (const auto camera = GameCamera()) {
				gamePitch = -std::asin(std::clamp(Column(camera->axes, 0).z, -1.0f, 1.0f));
			}
		}

		// after the 1st person camera's update
		void Hand()
		{
			const auto playerCamera = RE::PlayerCamera::GetSingleton();
			const auto root = playerCamera ? playerCamera->cameraRoot.get() : nullptr;
			const auto player = RE::PlayerCharacter::GetSingleton();
			if (!handing.on || !root || !player) {
				return;
			}
			// (should the game not have set it since: it is where we left it)
			if (handing.placed && root->local.translate == handing.written.translate && SameRotation(root->local.rotate, handing.written.rotate)) {
				root->local = handing.live;
			}
			handing.live = root->local;
			const auto game = GameCamera();
			if (!game) {
				handing.on = false;
				return;
			}
			const float w = std::clamp(handing.blend.x, 0.0f, 1.0f);
			const auto  position = Lerp(player->GetPosition() + handing.from, game->position, w);
			const auto  axes = Slerp(handing.axes, game->axes, w);
			PlaceCamera(position, axes);
			handing.placed = true;
			handing.written = root->local;
			placedCamera = { position, axes, true };
		}

		void AdvanceHanding(float a_delta)
		{
			if (!handing.on) {
				return;
			}
			const auto camera = RE::PlayerCamera::GetSingleton();
			if (!camera || !camera->IsInFirstPerson()) {
				handing.waited += a_delta;
				if (handing.waited > 0.5f) {
					handing.on = false;
				}
				return;
			}
			handing.blend.Step(a_delta);
			if (!handing.blend.Moving()) {
				const auto root = camera->cameraRoot.get();
				if (handing.placed && root) {
					root->local = handing.live;
				}
				handing.on = false;
				placedCamera.set = false;
			}
		}

		void StartSettle()
		{
			if (lateOverOthers && lastPlaced.set) {
				settleFrom = lastPlaced.position;
				settleFromAxes = lastPlaced.axes;
				settling = true;
				settleBlending = false;
				settleWaited = 0.0f;
				settleBlend = 0.0f;
			}
			lastPlaced.set = false;
		}

		void StopSettle()
		{
			settling = false;
			placedCamera.set = false;
			lastPlaced.set = false;
		}

		void AdvanceSettle(float a_delta)
		{
			if (!settling) {
				return;
			}
			if (settleBlending) {
				settleBlend += a_delta / kSettleBlendTime;
				if (settleBlend >= 1.0f) {
					settling = false;
				}
			} else {
				settleWaited += a_delta;
			}
		}

		// late hook after the hold: ours waits where it ended, then eases into SmoothCam's camera of this frame
		void Settle()
		{
			if (!settling) {
				return;
			}
			const auto camera = RE::Main::WorldRootCamera();
			if (!camera) {
				settling = false;
				return;
			}
			const auto live = camera->world.translate;
			const auto liveAxes = AxesFromWorld(camera->world.rotate);
			if (!settleBlending) {
				const float turned = std::acos(std::clamp(Column(liveAxes, 0).Dot(Column(settleFromAxes, 0)), -1.0f, 1.0f));
				if (live.GetDistance(settleFrom) <= kSettleClose || turned > kSettleTurn || MoveInput() || settleWaited >= kSettleMaxWait) {
					settleBlending = true;
				}
			}
			const float w = settleBlending ? Smoother(settleBlend) : 0.0f;
			const auto  position = Lerp(settleFrom, live, w);
			const auto  axes = Slerp(settleFromAxes, liveAxes, w);
			PlaceCamera(position, axes);
			placedCamera = { position, axes, true };
		}

		// On the way back the game's camera itself can jump: other mods let go of it when the Book Menu closes, SmoothCam finds
		// its place again. Where ours flies back to follows it softly, and is exactly it at the end.
		void FollowLive(const NiPoint3& a_position, const NiMatrix3& a_axes)
		{
			constexpr float kFollow = 10.0f;  // a second
			const auto      player = RE::PlayerCharacter::GetSingleton();
			const NiPoint3  body = player ? player->GetPosition() : NiPoint3{};
			if (!state.following) {
				state.following = true;
				state.followed = state.start - body;
				state.followedAxes = state.startAxes;
			}
			const float arrived = 1.0f - Blend();
			const float w = std::max(1.0f - std::exp(-kFollow * delta), arrived * arrived * arrived * arrived);
			state.followed = Lerp(state.followed, a_position - body, w);
			state.followedAxes = Slerp(state.followedAxes, a_axes, w);
			state.start = body + state.followed;
			state.startAxes = state.followedAxes;
		}

		void Finish()
		{
			state.active = false;
			SmoothCam::GiveBack();
			StartSettle();
			state = {};
		}

		// runs after the 3rd person camera update (the game has just set the camera root)
		// a_late: from the hook over the other camera mods (lateCamera), else from our first one
		void OnThirdPersonCamera(bool a_late)
		{
			if (!state.active) {
				if (a_late) {
					Settle();
				}
				return;
			}
			if (lateCamera != a_late) {
				return;  // the camera is moved by the other hook
			}
			ReadGamePitch();
			const auto goal = target ? target() : std::nullopt;
			if (!goal) {
				return;
			}
			if (lateOverOthers) {
				// Ours moves after SmoothCam has placed its own: it flies from where the camera was right before and, on the
				// way back, to SmoothCam's camera of the moment. SmoothCam writes the drawn camera's world transform itself:
				// that is read, not the camera root's.
				if (const auto camera = RE::Main::WorldRootCamera()) {
					if (!state.saved) {
						state.saved = true;
						state.savedPosition = camera->world.translate;
						state.savedAxes = AxesFromWorld(camera->world.rotate);
					}
					if (state.in) {
						state.start = state.savedPosition;
						state.startAxes = state.savedAxes;
					} else {
						FollowLive(camera->world.translate, AxesFromWorld(camera->world.rotate));
					}
				}
			} else {
				// fallback: SmoothCam's camera hook runs after ours, so SmoothCam is asked for the camera
				if (!SmoothCam::HasCamera()) {
					SmoothCam::Take(true);
					if (!SmoothCam::HasCamera()) {
						return;
					}
				}
				if (!state.in) {
					// flying back: to where the game has the camera this frame (with SmoothCam to its goal)
					if (const auto camera = GameCamera()) {
						const auto smooth = SmoothCam::Goal();
						FollowLive(smooth ? *smooth : camera->position, camera->axes);
					}
				}
			}
			const float s = Blend();
			Pose        pose{ Lerp(state.start, goal->position, s), Slerp(state.startAxes, goal->axes, s) };
			if (limit) {
				limit(pose);
			}
			PlaceCamera(pose.position, pose.axes);
			placedCamera = { pose.position, pose.axes, true };
			lastPlaced = placedCamera;
		}

		struct FirstPersonUpdate
		{
			static void thunk(RE::TESCameraState* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_next)
			{
				func(a_this, a_next);
				if (fromFirst) {
					OnThirdPersonCamera(lateCamera);
				}
				Hand();
				if (after) {
					after();
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// some furniture has a camera of its own
		struct FurnitureUpdate
		{
			static void thunk(RE::TESCameraState* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_next)
			{
				func(a_this, a_next);
				OnThirdPersonCamera(lateCamera);
				if (after) {
					after();
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct ThirdPersonUpdate
		{
			static void thunk(RE::TESCameraState* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_next)
			{
				func(a_this, a_next);
				OnThirdPersonCamera(false);
				if (after) {
					after();
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// the same function hooked again once a game is loaded: around SmoothCam's hook (it hooks it then), so our
		// camera moves after SmoothCam has placed its own
		struct ThirdPersonUpdateLate
		{
			static void thunk(RE::TESCameraState* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_next)
			{
				func(a_this, a_next);
				OnThirdPersonCamera(true);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	RE::NiMatrix3 AxesFromWorld(const RE::NiMatrix3& a_rotate)
	{
		// Gamebryo cameras look along their +X with +Y up
		const NiPoint3 forward = Column(a_rotate, 0);
		const NiPoint3 up = Column(a_rotate, 1);
		return FromColumns(forward, up, forward.Cross(up));
	}

	RE::NiMatrix3 LookAxes(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to)
	{
		const NiPoint3 forward = Normalized(a_to - a_from, { 0.0f, 1.0f, 0.0f });
		NiPoint3       up = NiPoint3{ 0.0f, 0.0f, 1.0f } - forward * forward.z;
		up = Normalized(up, { 0.0f, 1.0f, 0.0f });
		return FromColumns(forward, up, forward.Cross(up));
	}

	bool ThirdPersonCamera()
	{
		const auto camera = RE::PlayerCamera::GetSingleton();
		return camera && camera->currentState && (camera->currentState->id == RE::CameraState::kThirdPerson ||
				camera->currentState->id == RE::CameraState::kFurniture);
	}

	std::optional<Pose> GameCamera()
	{
		const auto playerCamera = RE::PlayerCamera::GetSingleton();
		const auto root = playerCamera ? playerCamera->cameraRoot.get() : nullptr;
		const auto camera = RE::Main::WorldRootCamera();
		const auto relative = root && camera ? CameraInRoot(root, camera) : std::nullopt;
		if (!relative) {
			return std::nullopt;
		}
		const NiTransform rootWorld = root->parent ? Combine(root->parent->world, root->local) : root->local;
		const NiTransform world = Combine(rootWorld, *relative);
		return Pose{ world.translate, AxesFromWorld(world.rotate) };
	}

	std::optional<float> GamePitch() { return gamePitch; }

	void InstallHooks(AfterFn a_after, LimitFn a_limit)
	{
		after = a_after;
		limit = a_limit;
		REL::Relocation<std::uintptr_t> firstPerson{ RE::VTABLE_FirstPersonState[0] };
		FirstPersonUpdate::func = firstPerson.write_vfunc(0x3, FirstPersonUpdate::thunk);
		REL::Relocation<std::uintptr_t> thirdPerson{ RE::VTABLE_ThirdPersonState[0] };
		ThirdPersonUpdate::func = thirdPerson.write_vfunc(0x3, ThirdPersonUpdate::thunk);
		REL::Relocation<std::uintptr_t> furniture{ RE::VTABLE_FurnitureCameraState[0] };
		FurnitureUpdate::func = furniture.write_vfunc(0x3, FurnitureUpdate::thunk);
		logs::info("Hooked FirstPersonState / ThirdPersonState / FurnitureCameraState::Update");
	}

	void InstallLateHook()
	{
		static bool installed{ false };
		if (installed) {
			return;
		}
		installed = true;
		REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_ThirdPersonState[0] };
		const auto current = *reinterpret_cast<const std::uintptr_t*>(vtable.address() + 0x3 * sizeof(std::uintptr_t));
		lateOverOthers = current != reinterpret_cast<std::uintptr_t>(&ThirdPersonUpdate::thunk);
		ThirdPersonUpdateLate::func = vtable.write_vfunc(0x3, ThirdPersonUpdateLate::thunk);
		lateCamera = true;
		logs::info("3rd person camera hook {}", lateOverOthers ? "placed over another mod's (SmoothCam): our camera moves after it" :
		                                                           "placed again (no other mod hooked it)");
	}

	void Begin(TargetFn a_target, float a_time, bool a_fromHere)
	{
		const auto camera = RE::Main::WorldRootCamera();
		if (!camera) {
			return;
		}
		StopSettle();
		handing.on = false;
		target = a_target;
		const bool wasActive = state.active;
		if (!wasActive) {
			state = {};
			// from the camera as it was last drawn (SmoothCam places it after the game's camera update)
			state.start = camera->world.translate;
			state.startAxes = AxesFromWorld(camera->world.rotate);
			// (the first 3rd person update puts the camera behind the player: that is not where ours comes from)
			state.fromHere = a_fromHere;
			state.saved = a_fromHere;
			state.savedPosition = state.start;
			state.savedAxes = state.startAxes;
		} else if (!state.in) {
			// (turned back on its way out: from where that was going)
			state.saved = true;
			state.savedPosition = state.start;
			state.savedAxes = state.startAxes;
		}
		state.active = true;
		state.in = true;
		state.following = false;
		state.blend.Go(1.0f, a_time);
		SmoothCam::Take(false);  // its crosshair; the camera only in the fallback, when ours first moves it
	}

	void End(float a_time)
	{
		if (!state.active) {
			return;
		}
		if (state.in) {
			state.in = false;
			state.blend.Go(0.0f, a_time);
		}
	}

	void Stop()
	{
		if (state.active) {
			SmoothCam::GiveBack();
		}
		state = {};
		StopSettle();
	}

	void HandOver(float a_time)
	{
		const auto player = RE::PlayerCharacter::GetSingleton();
		const bool had = state.active && lastPlaced.set && player;
		const auto was = lastPlaced;
		Stop();
		if (had) {
			handing = {};
			handing.on = true;
			handing.from = was.position - player->GetPosition();
			handing.axes = was.axes;
			handing.blend.Go(1.0f, a_time);
		}
	}

	void FromFirstPerson(bool a_on) { fromFirst = a_on; }

	bool Active() { return state.active; }
	bool In() { return state.active && state.in; }
	float Amount() { return state.active ? Blend() : 0.0f; }
	std::optional<NiPoint3> Start() { return state.active ? std::optional(state.start) : std::nullopt; }
	std::optional<NiPoint3> Placed() { return state.active && lastPlaced.set ? std::optional(lastPlaced.position) : std::nullopt; }

	void Update(float a_delta)
	{
		delta = a_delta;
		AdvanceSettle(a_delta);
		AdvanceHanding(a_delta);
		if (!state.active) {
			return;
		}
		if (!ThirdPersonCamera() && !fromFirst) {
			return;  // a menu or 1st person has it: the blend waits
		}
		state.blend.Step(a_delta);
		if (!state.in && !state.blend.Moving()) {
			Finish();
		}
	}

	void PlaceAgain()
	{
		if (placedCamera.set) {
			placedCamera.set = false;
			PlaceCamera(placedCamera.position, placedCamera.axes);
			if (const auto camera = RE::PlayerCamera::GetSingleton(); handing.on && camera && camera->cameraRoot) {
				handing.written = camera->cameraRoot->local;
			}
		} else if (state.active && state.in && state.fromHere && !lastPlaced.set) {
			PlaceCamera(state.start, state.startAxes);  // (between the game's 1st and 3rd person: neither moves it yet)
		}
	}

	void Reset()
	{
		if (state.active) {
			SmoothCam::GiveBack();
		}
		state = {};
		handing = {};
		fromFirst = false;
		StopSettle();
	}
}
