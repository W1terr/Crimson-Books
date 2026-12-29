#include "Falling.h"

#include "FallPath.h"
#include "MathUtil.h"

namespace Falling
{
	using namespace MathUtil;

	namespace
	{
		constexpr float kLookAfter = 0.4f;  // seconds until it's looked at again
		constexpr float kFellAtLeast = 3.0f;
		constexpr float kSpinMost = 6.0f;  // radians a second

		struct Last
		{
			RE::ObjectRefHandle ref;
			NiPoint3            from;
			NiPoint3            velocity;
			NiPoint3            spin;
			float               time{ 0.0f };
			int                 looks{ 0 };
		};
		std::optional<Last> last;
		FallPath            path;
		RE::ObjectRefHandle guided;  // what keeps to it

		constexpr float kAlone = 0.035f;    // so long its way is worked out, then the physics' own takes over
		constexpr float kOver = 0.1f;
		constexpr float kNear = 4.0f;  // this close the game draws it right
		constexpr float kTurned = 20.0f * 3.14159265f / 180.0f;

		// each body, the model and the body's bone seen from it, as they were before it was let go
		struct Part
		{
			NiTransform root;
			NiTransform bone;
		};
		struct Followed
		{
			RE::ObjectRefHandle            ref;
			RE::NiPointer<RE::NiAVObject>  model;
			std::vector<Part>              parts;
			NiTransform                    from;
			NiPoint3                       velocity;
			NiPoint3                       spin;
			float                          time{ 0.0f };
		};
		std::optional<Followed> followed;

		template <class F>
		int ForBodies(RE::NiAVObject* a_root, F a_do)
		{
			int count = 0;
			if (a_root) {
				RE::BSVisit::TraverseScenegraphCollision(a_root, [&](RE::bhkNiCollisionObject* a_collision) {
					if (const auto body = a_collision->body ? a_collision->body->AsBhkRigidBody() : nullptr) {
						a_do(body, a_collision->sceneObject);
						++count;
					}
					return RE::BSVisit::BSVisitControl::kContinue;
				});
			}
			return count;
		}

		// (Havok has a node's rotation as it is)
		NiTransform PoseOf(RE::bhkRigidBody* a_body)
		{
			const float      scale = RE::bhkWorld::GetWorldScale();
			RE::hkVector4    at;
			RE::hkQuaternion turn;
			a_body->GetPosition(at);
			a_body->GetRotation(turn);
			const float* p = at.quad.m128_f32;
			const float* q = turn.vec.quad.m128_f32;
			NiTransform  pose;
			pose.translate = { p[0] / scale, p[1] / scale, p[2] / scale };
			pose.rotate = ToMatrix(Quat{ q[3], q[0], q[1], q[2] });
			pose.scale = 1.0f;
			return pose;
		}

		void SetPose(RE::bhkRigidBody* a_body, const NiTransform& a_pose)
		{
			const float      scale = RE::bhkWorld::GetWorldScale();
			const auto&      p = a_pose.translate;
			const Quat       q = ToQuat(a_pose.rotate);
			RE::hkVector4    at(p.x * scale, p.y * scale, p.z * scale, 0.0f);
			RE::hkQuaternion turn;
			turn.vec = RE::hkVector4(q.x, q.y, q.z, q.w);
			a_body->SetPositionAndRotation(at, turn);
		}

		// (the velocity wakes it: a body put somewhere else stays asleep in the air)
		void Push(RE::TESObjectREFR* a_ref, const NiPoint3& a_velocity, const NiPoint3& a_spin)
		{
			a_ref->SetMotionType(RE::hkpMotion::MotionType::kDynamic, true);
			const float scale = RE::bhkWorld::GetWorldScale();
			ForBodies(a_ref->Get3D(), [&](RE::bhkRigidBody* a_body, RE::NiAVObject*) {
				a_body->SetLinearVelocity(RE::hkVector4(a_velocity.x * scale, a_velocity.y * scale, a_velocity.z * scale, 0.0f));
				a_body->SetAngularVelocity(RE::hkVector4(a_spin.x, a_spin.y, a_spin.z, 0.0f));
			});
		}

		// the middle of its bodies, and how fast they go
		std::optional<std::pair<NiPoint3, NiPoint3>> Moving(RE::NiAVObject* a_root)
		{
			const float scale = RE::bhkWorld::GetWorldScale();
			NiPoint3    center;
			NiPoint3    velocity;
			const int   count = ForBodies(a_root, [&](RE::bhkRigidBody* a_body, RE::NiAVObject*) {
				RE::hkVector4 at;
				a_body->GetCenterOfMassWorld(at);
				center += NiPoint3{ at.quad.m128_f32[0], at.quad.m128_f32[1], at.quad.m128_f32[2] };
				if (const auto body = a_body->GetRigidBody()) {
					const float* v = body->motion.linearVelocity.quad.m128_f32;
					velocity += NiPoint3{ v[0], v[1], v[2] };
				}
			});
			if (count == 0) {
				return std::nullopt;
			}
			const float each = 1.0f / (scale * static_cast<float>(count));
			return std::pair{ center * each, velocity * each };
		}

		void Guide(float a_delta)
		{
			if (!path.On() || a_delta <= 0.0f) {
				return;
			}
			const auto ref = guided.get();
			const auto root = ref && !ref->IsDisabled() ? ref->Get3D() : nullptr;
			const auto now = Moving(root);
			if (!now || !std::isfinite(now->first.Length() + now->second.Length())) {
				path.Stop();
				return;
			}
			const auto  want = path.Step(now->first, now->second, a_delta);
			const float scale = RE::bhkWorld::GetWorldScale();
			if (!path.On()) {
				logs::debug("It was guided down: landed after {:.2f} s, pushed {:.1f} units off its way at most", path.Landed(), path.Pushed());
				return;
			}
			ForBodies(root, [&](RE::bhkRigidBody* a_body, RE::NiAVObject*) {
				const auto body = a_body->GetRigidBody();
				if (!body) {
					return;
				}
				// (up and down each goes its own way: a cover still falls shut)
				const float up = std::min(body->motion.linearVelocity.quad.m128_f32[2], FallPath::kBounce * scale);
				a_body->SetLinearVelocity(RE::hkVector4(want.x * scale, want.y * scale, up, 0.0f));
				const float*   w = body->motion.angularVelocity.quad.m128_f32;
				const NiPoint3 spin{ w[0], w[1], w[2] };
				if (const float fast = spin.Length(); fast > kSpinMost) {
					const NiPoint3 less = spin * (kSpinMost / fast);
					a_body->SetAngularVelocity(RE::hkVector4(less.x, less.y, less.z, 0.0f));
				}
			});
		}

		float AngleBetween(const NiMatrix3& a_from, const NiMatrix3& a_to)
		{
			const NiMatrix3 turn = a_from.Transpose() * a_to;
			return std::acos(std::clamp((turn.entry[0][0] + turn.entry[1][1] + turn.entry[2][2] - 1.0f) * 0.5f, -1.0f, 1.0f));
		}
	}

	bool Can(RE::NiAVObject* a_root)
	{
		return ForBodies(a_root, [](RE::bhkRigidBody*, RE::NiAVObject*) {}) > 0;
	}

	bool Let(RE::TESObjectREFR* a_ref, const NiTransform& a_world, const NiPoint3& a_velocity, const NiPoint3& a_spin)
	{
		const auto root = a_ref ? a_ref->Get3D() : nullptr;
		if (!root || !root->parent || !Can(root)) {
			return false;
		}
		// where its bodies are on the model
		const NiTransform        was = root->world;
		std::vector<NiTransform> bodies;
		std::vector<Part>        parts;
		ForBodies(root, [&](RE::bhkRigidBody* a_body, RE::NiAVObject* a_bone) {
			const auto pose = PoseOf(a_body);
			bodies.push_back(ToLocal(was, pose));
			parts.push_back({ ToLocal(pose, was), a_bone ? ToLocal(pose, a_bone->world) : NiTransform{} });
		});

		NiTransform to = a_world;
		to.scale = was.scale;
		a_ref->SetPosition(to.translate);
		a_ref->SetAngle(AnglesOf(to.rotate));
		a_ref->Update3DPosition(true);
		root->local = ToLocal(root->parent->world, to);
		RE::NiUpdateData update{};
		root->Update(update);
		std::size_t next = 0;
		ForBodies(root, [&](RE::bhkRigidBody* a_body, RE::NiAVObject*) {
			if (next < bodies.size()) {
				SetPose(a_body, Combine(to, bodies[next++]));
			}
		});
		Push(a_ref, a_velocity, a_spin);
		last = Last{ a_ref->GetHandle(), to.translate, a_velocity, a_spin };
		if (const auto now = Moving(root)) {
			path.Start(now->first, a_velocity);
			guided = a_ref->GetHandle();
		}
		followed = Followed{ a_ref->GetHandle(), RE::NiPointer<RE::NiAVObject>(root), std::move(parts), to, a_velocity, a_spin };
		logs::debug("It falls from {:.0f} {:.0f} {:.0f} ({} collision bodies, {:.1f} units from where it lay)", to.translate.x, to.translate.y, to.translate.z,
			bodies.size(), was.translate.GetDistance(to.translate));
		return true;
	}

	std::optional<Way> Follow(float a_delta)
	{
		const auto ref = followed ? followed->ref.get() : nullptr;
		if (!ref || ref->IsDisabled() || ref->Get3D() != followed->model.get()) {
			followed.reset();
			return std::nullopt;
		}
		auto& way = *followed;
		way.time += a_delta;
		const float t = way.time;
		const float speed = way.spin.Length();
		Way         result;
		result.pose = way.from;
		result.pose.translate += way.velocity * t + NiPoint3{ 0.0f, 0.0f, -0.5f * kGravity * t * t };
		if (speed > 0.001f) {
			result.pose.rotate = AxisAngle(way.spin / speed, speed * t) * way.from.rotate;
		}
		const float weight = Smooth(std::clamp((t - kAlone) / kOver, 0.0f, 1.0f));
		const float slack = kNear + (way.velocity.Length() + kGravity * t) * a_delta * 1.5f;  // (it may be a frame behind)
		std::size_t next = 0;
		result.drawn = true;
		float off = 0.0f;
		ForBodies(way.model.get(), [&](RE::bhkRigidBody* a_body, RE::NiAVObject* a_bone) {
			if (next >= way.parts.size()) {
				return;
			}
			const auto& part = way.parts[next];
			const auto  body = PoseOf(a_body);
			if (next == 0) {
				const auto pose = Combine(body, part.root);
				result.pose.translate = Lerp(result.pose.translate, pose.translate, weight);
				result.pose.rotate = Slerp(result.pose.rotate, pose.rotate, weight);
			}
			if (a_bone) {
				const auto  bone = Combine(body, part.bone);
				const float turned = AngleBetween(bone.rotate, a_bone->world.rotate);
				off = std::max(off, turned);
				result.drawn = result.drawn && turned < kTurned && bone.translate.GetDistance(a_bone->world.translate) < slack;
			}
			++next;
		});
		result.drawn = result.drawn && next == way.parts.size();
		if (!result.drawn) {
			logs::debug("{:.3f} s after it was let go the game draws it {:.0f} degrees off", t, off * 180.0f / 3.14159265f);
		}
		return result;
	}

	void Tick(float a_delta)
	{
		Guide(a_delta);
		if (!last) {
			return;
		}
		last->time += a_delta;
		if (last->time < kLookAfter) {
			return;
		}
		last->time = 0.0f;
		const auto ref = last->ref.get();
		const auto root = ref ? ref->Get3D() : nullptr;
		if (!root) {
			last.reset();
			return;
		}
		const float fell = last->from.z - root->world.translate.z;
		const float away = root->world.translate.GetDistance(last->from);
		if (away >= kFellAtLeast || last->looks > 0) {
			logs::debug("It is {:.1f} units lower now, {:.1f} away from the hands", fell, away);
			last.reset();
			return;
		}
		logs::warn("It hangs in the air ({:.1f} units from the hands): pushed once more", away);
		++last->looks;
		Push(ref.get(), last->velocity, last->spin);
	}

	void Reset()
	{
		last.reset();
		followed.reset();
		path.Stop();
	}
}
