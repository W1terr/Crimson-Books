#pragma once

#include "MathUtil.h"

// The 3rd person camera flying in close to the hands and back (Item Inspection's camera): it starts where the camera
// is, eases into the target the reader gives every frame and, at the end, eases back into wherever the game (or
// SmoothCam) has the camera by then. SmoothCam is asked for its crosshair and, when its camera hook runs after ours,
// for the camera too; normally ours is placed again after SmoothCam's (a second hook once a game is loaded).
namespace Camera
{
	struct Pose
	{
		RE::NiPoint3  position;
		RE::NiMatrix3 axes;  // columns forward, up, right (how the rendered camera's world rotation is built)
	};

	using TargetFn = std::optional<Pose> (*)();
	using AfterFn = void (*)();
	using LimitFn = void (*)(Pose&);  // the last word on where the camera is and looks this frame

	void InstallHooks(AfterFn a_after, LimitFn a_limit);  // SKSE load: FirstPersonState / ThirdPersonState::Update
	void InstallLateHook();              // after a game is loaded (SmoothCam hooks the same function then)

	// takes the 3rd person camera from where it is now and flies it to a_target over a_time seconds
	// (a_fromHere: the game's camera is going elsewhere right now, ours starts from where it was drawn last)
	void Begin(TargetFn a_target, float a_time, bool a_fromHere = false);
	// flies back to the game's camera over a_time seconds; Active() until it's there
	void End(float a_time);
	// the camera is the game's again right away (a switch to 1st person, a menu took over)
	void Stop();
	// Stop, but the game's 1st person camera takes over softly: from where ours is, over a_time seconds
	void HandOver(float a_time);
	// the game's camera won't leave 1st person: ours is placed from there
	void FromFirstPerson(bool a_on);
	bool Active();
	bool In();          // flying in or in (not on the way back)
	float Amount();     // 0 = the game's camera, 1 = the target (eased)
	std::optional<RE::NiPoint3> Start();   // where it flies in from / back to (while Active)
	std::optional<RE::NiPoint3> Placed();  // where it was placed last (while Active)

	void Update(float a_delta);  // the player's update: the blend moves on
	void PlaceAgain();           // the end of the player's update: our placement once more (see Camera.cpp)
	void Reset();                // game load

	bool ThirdPersonCamera();               // the camera is in its 3rd person state (some furniture has its own)
	std::optional<Pose> GameCamera();       // where the game put the rendered camera this frame
	std::optional<float> GamePitch();       // how far down its camera looks, under ours (known while our target is asked for)
	RE::NiMatrix3 AxesFromWorld(const RE::NiMatrix3& a_rotate);
	RE::NiMatrix3 LookAxes(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to);  // forward, up, right
}
