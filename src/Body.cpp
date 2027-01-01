#include "Body.h"

#include "AnimClips.h"
#include "BodyMath.h"
#include "MathUtil.h"
#include "Motion.h"
#include "SkinNodes.h"
#include "SkinSlots.h"

namespace Body
{
	namespace
	{
		using M::Cross;
		using M::Dot;
		using M::Length;
		using M::Normalized;
		using RE::NiAVObject;
		using RE::NiMatrix3;
		using RE::NiPoint3;
		using RE::NiPointer;
		using RE::NiTransform;

		// palm center in hand bone space (vanilla skeleton: fingers along +Z, middle finger base 8.3 out, palm faces -Y)
		const NiPoint3 kPalmCenter{ 0.0f, -1.4f, 4.4f };
		// elbow bend normal (upper arm direction x forearm direction) in the upper arm's and the forearm's own space, as the
		// vanilla standing idles have it: male, female; left, right
		const NiPoint3 kHingeUpper[2][2]{ { { -0.969238f, -0.246124f, 0.0f }, { -0.996021f, 0.089119f, 0.0f } }, { { -0.850200f, 0.526460f, 0.0f }, { -0.741456f, -0.671001f, 0.0f } } };
		const NiPoint3 kHingeFore[2][2]{ { { -0.946729f, -0.322030f, 0.0f }, { -0.980615f, 0.195947f, 0.0f } }, { { -0.905546f, 0.424249f, 0.0f }, { -0.778857f, -0.627201f, 0.0f } } };

		constexpr float       kThighThick = 9.0f;  // from its bone to a hand lying on it
		constexpr float       kPalmTilt = 0.35f;   // ... its palm a little towards the other leg
		constexpr std::size_t kLeftThigh = 2;      // in Clips::kLegs, the knee after it
		constexpr std::size_t kRightThigh = 6;
		constexpr float kMaxWrist = 85.0f * M::kDegrees;
		constexpr float kMaxHeadTurn = 70.0f * M::kDegrees;
		constexpr float kNeckShare = 0.4f;
		constexpr std::array kTwistShare{ 0.66f, 0.33f };  // ForearmTwist1 sits near the wrist, Twist2 halfway up
		// The upper arm's two (the second one hangs on the first): every animation of the game takes the arm's turn about itself off
		// the first again and gives the second half of it back, that keeps the shoulder's skin still. How they are at rest: left, right.
		constexpr float kUpperTwistShare[2]{ -1.0f, 0.5f };
		const M::Quat   kUpperTwistRest[2]{ { 0.0f, -0.7071068f, 0.0f, -0.7071068f }, { 0.7070946f, -0.0042122f, -0.7070940f, -0.0042122f } };
		constexpr float kUpperTwistFar = 7.04f;  // from the first to the second

		bool brokenLogged{ false };

		bool Finite(const NiMatrix3& a_m)
		{
			for (const auto& row : a_m.entry) {
				for (const float value : row) {
					if (!std::isfinite(value)) {
						return false;
					}
				}
			}
			return true;
		}

		struct Joint
		{
			NiPointer<NiAVObject> node;
			NiMatrix3             base;     // the animated local rotation this frame
			NiMatrix3             written;  // what we wrote last
			bool                  wrote{ false };

			explicit operator bool() const { return node != nullptr; }

			// puts the animated rotation back if the animation didn't overwrite ours; true if it did that
			bool Begin()
			{
				if (!node) {
					return false;
				}
				bool restored = false;
				if (wrote && M::Same(node->local.rotate, written)) {
					node->local.rotate = base;
					restored = true;
				} else {
					base = node->local.rotate;
				}
				wrote = false;
				return restored;
			}

			// (never a broken number: it would stay in the bone and in everything that follows it, physics too)
			void Write(const NiMatrix3& a_local)
			{
				if (!Finite(a_local)) {
					if (!brokenLogged) {
						brokenLogged = true;
						logs::error("{}: the pose came out broken, kept as animated", node->name.c_str());
					}
					return;
				}
				node->local.rotate = a_local;
				written = a_local;
				wrote = true;
			}

			void WriteWorld(const NiMatrix3& a_world)
			{
				const NiMatrix3 parent = node->parent ? node->parent->world.rotate : M::Identity();
				Write(parent.Transpose() * a_world);
			}

			void Update()
			{
				RE::NiUpdateData context{};
				node->Update(context);
			}

			bool Release()
			{
				bool restored = false;
				if (node && wrote && M::Same(node->local.rotate, written)) {
					node->local.rotate = base;
					restored = true;
				}
				wrote = false;
				node.reset();
				return restored;
			}
		};

		struct Finger
		{
			Joint joint;
			int   index{ 0 };  // 0 thumb .. 4 little finger
		};

		struct Arm
		{
			Joint               clavicle;
			Joint               upper;
			Joint               fore;
			Joint               hand;
			std::array<Joint, 2> twist;
			std::array<Joint, 2> upperTwist;
			std::vector<Finger> fingers;
			NiPoint3            hingeUpper;
			NiPoint3            hingeFore;
			std::array<NiTransform, 3> animated;  // upper, forearm, hand world before anything of ours
			float               twistAngle{ 0.0f };
			NiPoint3            foreAxis{ 0.0f, 0.0f, 1.0f };
		};

		// a bone the clips have (spine, neck, head relative to the 3D root; arm bones relative to the chest)
		struct Posed
		{
			Joint* joint{ nullptr };
			int    side{ -1 };   // -1 spine / neck / head, else the arm
			int    index{ -1 };  // in Clips::kBones
		};

		// a bone's world rotation before and after the clip's pose
		struct Turned
		{
			NiAVObject*       node;
			NiMatrix3         before;
			NiMatrix3         after;
		};

		// skin bone slots without a node (finger / twist bones the skeleton lacks): the game points them at some
		// transform that follows the animated arm, so they get our own transform that follows the posed arm
		struct Redirect
		{
			NiPointer<RE::NiSkinInstance> skin;
			std::uint32_t                 index{ 0 };
			const NiTransform*            original{ nullptr };
			std::unique_ptr<NiTransform>  own;
			int                           arm{ 0 };
			int                           bone{ 0 };  // 0 upper arm, 1 forearm, 2 hand
			float                         twist{ 0.0f };
			NiTransform                   originalValue;
			std::optional<NiTransform>    fixed;  // no game transform: kept relative to the arm bone like this
			NiPointer<NiAVObject>         joint;  // it is this finger or twist bone: it goes where that one is
		};

		struct State
		{
			NiPointer<NiAVObject>  root;
			std::array<Joint, 3>   spine;
			Joint                  neck;
			Joint                  head;
			std::array<Arm, 2>     arms;
			std::vector<Redirect>  redirects;
			std::vector<Posed>     clip;  // parents first
			std::array<Joint, Clips::kLegCount> legs;
			NiPoint3               hipsBase;     // the animated hips' place this frame
			NiPoint3               hipsWritten;  // ours
			bool                   hipsWrote{ false };
			std::uint64_t          meshes{ 0 };  // which skinned meshes hang on the skeleton (see MeshesChanged)
			bool                   meshesChanged{ false };
			float                  scale{ 1.0f };
			std::vector<Turned>    turned;
			float                  clipWeight{ 0.0f };  // how much of the clip's pose the arms have this frame
			bool                   ready{ false };
			bool                   lateLogged{ false };
			bool                   motionLogged{ false };
		};

		State state;

		NiAVObject* Find(NiAVObject* a_root, const std::string& a_name)
		{
			return a_root ? a_root->GetObjectByName(a_name) : nullptr;
		}

		// For each bone name, the node the skinned meshes follow (the one most skin slots point at). A mesh can carry
		// nodes named like skeleton bones (rigid parts of armor); the first node by that name may be one of those,
		// and posing it moves nothing you see.
		std::unordered_map<std::string, NiAVObject*> SkinBones(NiAVObject* a_root, const SkinNodes& a_nodes)
		{
			std::unordered_map<std::string, std::unordered_map<NiAVObject*, int>> counts;
			RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
				auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
				if (!skin || !skin->skinData || !skin->bones) {
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				const std::uint32_t count = skin->skinData->GetBoneCount();
				for (std::uint32_t i = 0; i < count; ++i) {
					if (auto* bone = skin->bones[i]; a_nodes.Has(bone) && !bone->name.empty()) {
						++counts[bone->name.c_str()][bone];
					}
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			std::unordered_map<std::string, NiAVObject*> result;
			for (const auto& [name, nodes] : counts) {
				const auto best = std::ranges::max_element(nodes, {}, [](const auto& a_entry) { return a_entry.second; });
				result.emplace(name, best->first);
			}
			return result;
		}

		std::unordered_map<std::string, NiAVObject*> skinBones;
		KeepMotion                                   motion;  // (what hangs on the body: the game has updated it once this frame)

		// a skeleton bone by name: the node the skin follows, else the first by that name
		NiAVObject* Bone(NiAVObject* a_root, const std::string& a_name)
		{
			auto*      byName = Find(a_root, a_name);
			const auto it = skinBones.find(a_name);
			if (it == skinBones.end() || it->second == byName) {
				return byName;
			}
			logs::info("{}: the first node by that name isn't the one your skin follows (another mesh has a node named like it); "
				"posing the skin's", a_name);
			return it->second;
		}

		NiAVObject* Ancestor(NiAVObject* a_node, const std::string& a_name)
		{
			for (auto* node = a_node ? a_node->parent : nullptr; node; node = node->parent) {
				if (node->name == a_name.c_str()) {
					return node;
				}
			}
			return nullptr;
		}

		bool IsArmBone(const NiAVObject* a_node)
		{
			for (auto& arm : state.arms) {
				if (a_node == arm.upper.node.get() || a_node == arm.fore.node.get() || a_node == arm.hand.node.get()) {
					return true;
				}
			}
			return false;
		}

		// The finger or twist bone a slot without a node belongs to: the one the game shows in the same place, else the one that
		// lies there in the mesh's rest pose. (Glued to the hand, the fingers stayed as stiff as the mesh is made.)
		NiAVObject* JointOf(const RE::NiSkinInstance* a_skin, std::uint32_t a_index)
		{
			if (const auto* shown = a_skin->boneWorldTransforms[a_index]) {
				const auto same = [&](const Joint& a_joint) {
					if (!a_joint) {
						return false;
					}
					const auto& world = a_joint.node->world;
					return shown == &world || (Length(shown->translate - world.translate) < 0.1f && Dot(M::Column(shown->rotate, 0), M::Column(world.rotate, 0)) > 0.99f &&
												  Dot(M::Column(shown->rotate, 2), M::Column(world.rotate, 2)) > 0.99f);
				};
				for (const auto& arm : state.arms) {
					for (const auto& finger : arm.fingers) {
						if (same(finger.joint)) {
							return finger.joint.node.get();
						}
					}
					for (const auto& twist : arm.twist) {
						if (same(twist)) {
							return twist.node.get();
						}
					}
					for (const auto& twist : arm.upperTwist) {
						if (same(twist)) {
							return twist.node.get();
						}
					}
				}
			}
			auto* const         data = a_skin->skinData.get();
			const std::uint32_t count = data->GetBoneCount();
			bool                anchored = false;  // (a hand, a forearm or an upper arm to look from)
			for (int side = 0; side < 2; ++side) {
				const auto& arm = state.arms[side];
				for (std::uint32_t slot = 0; slot < count && !anchored; ++slot) {
					anchored = a_skin->bones[slot] && (a_skin->bones[slot] == arm.hand.node.get() || a_skin->bones[slot] == arm.fore.node.get() ||
														  a_skin->bones[slot] == arm.upper.node.get());
				}
				for (const bool hand : { true, false }) {
					const auto*   anchor = hand ? arm.hand.node.get() : arm.fore.node.get();
					std::uint32_t slot = 0;
					while (slot < count && a_skin->bones[slot] != anchor) {
						++slot;
					}
					if (slot == count) {
						continue;
					}
					// (how big this skeleton's hand or forearm is)
					const int   first = side == 1 ? Clips::kRightArm : Clips::kLeftArm;
					const int   from = first + (hand ? SkinSlots::kFromHand : SkinSlots::kForearm);
					const int   to = first + SkinSlots::kFromHand + (hand ? 4 : 0);  // the index finger's first joint, the hand
					const auto* end = hand ? state.root->GetObjectByName(Clips::kBones[static_cast<std::size_t>(to)].name) : arm.hand.node.get();
					const float size = end ? std::clamp(Length(end->local.translate) / Length(SkinSlots::RestFrom(from, to)), 0.5f, 2.0f) : 1.0f;
					const auto  at = (data->GetBoneDataSkinToBone(slot) * data->GetBoneDataSkinToBone(a_index).Invert()).translate;
					if (const int joint = SkinSlots::Joint(side, hand, at, size); joint >= 0) {
						for (const auto& posed : state.clip) {
							if (posed.index == joint) {
								return posed.joint->node.get();
							}
						}
					}
				}
				for (std::uint32_t slot = 0; slot < count; ++slot) {
					if (a_skin->bones[slot] != arm.upper.node.get()) {
						continue;
					}
					const auto at = (data->GetBoneDataSkinToBone(slot) * data->GetBoneDataSkinToBone(a_index).Invert()).translate;
					for (std::size_t i = 0; i < 2; ++i) {
						if (arm.upperTwist[i] && Length(at - NiPoint3{ 0.0f, 0.0f, kUpperTwistFar * static_cast<float>(i) }) < 0.5f) {
							return arm.upperTwist[i].node.get();
						}
					}
				}
			}
			if (!anchored) {
				if (const int joint = SkinSlots::ByRest(data->GetBoneDataSkinToBone(a_index).Invert().translate, SkinSlots::kAtFinger); joint >= 0) {
					for (const auto& posed : state.clip) {
						if (posed.index == joint) {
							return posed.joint->node.get();
						}
					}
				}
			}
			return nullptr;
		}

		void FindRedirects(const SkinNodes& a_nodes)
		{
			std::size_t meshes = 0;
			std::size_t joints = 0;
			RE::BSVisit::TraverseScenegraphGeometries(state.root.get(), [&](RE::BSGeometry* a_geometry) {
				auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
				if (!skin || !skin->skinData || !skin->bones || !skin->boneWorldTransforms) {
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				const std::uint32_t count = skin->skinData->GetBoneCount();
				bool                armMesh = false;
				for (std::uint32_t i = 0; i < count && !armMesh; ++i) {
					armMesh = skin->bones[i] ? IsArmBone(skin->bones[i]) :
					                           SkinSlots::ByRest(skin->skinData->GetBoneDataSkinToBone(i).Invert().translate, SkinSlots::kOnJoint) >= 0;
				}
				if (!armMesh) {
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				// Each slot without a node follows the arm bone of the slot nearest to it in the mesh's own rest pose
				// (picking by where the game shows the slot missed fingertips, which sit further than 9 out from the
				// hand bone, and they stretched).
				std::size_t found = 0;
				std::size_t missing = 0;
				auto*       data = skin->skinData.get();
				for (std::uint32_t i = 0; i < count; ++i) {
					if (skin->bones[i]) {
						continue;
					}
					++missing;
					if (auto* const joint = JointOf(skin, i)) {
						Redirect redirect;
						redirect.skin.reset(skin);
						redirect.index = i;
						redirect.original = skin->boneWorldTransforms[i];
						redirect.originalValue = redirect.original ? *redirect.original : joint->world;
						redirect.own = std::make_unique<NiTransform>(redirect.originalValue);
						redirect.joint.reset(joint);
						state.redirects.push_back(std::move(redirect));
						++found;
						++joints;
						continue;
					}
					const NiPoint3 bind = data->GetBoneDataSkinToBone(i).Invert().translate;
					std::uint32_t  nearest = count;
					float          best = 1e30f;
					for (std::uint32_t j = 0; j < count; ++j) {
						if (!a_nodes.Has(skin->bones[j])) {
							continue;
						}
						const float distance = Length(data->GetBoneDataSkinToBone(j).Invert().translate - bind);
						if (distance < best) {
							best = distance;
							nearest = j;
						}
					}
					if (nearest == count) {
						continue;
					}
					// the arm bone it belongs to: the nearest slot's bone or one of its parents
					int bestArm = -1;
					int bestBone = 0;
					for (auto* node = skin->bones[nearest]; node && bestArm < 0; node = node->parent) {
						for (int arm = 0; arm < 2 && bestArm < 0; ++arm) {
							const auto& chain = state.arms[arm];
							const std::array<const NiAVObject*, 3> bones{ chain.upper.node.get(), chain.fore.node.get(), chain.hand.node.get() };
							for (int k = 0; k < 3; ++k) {
								if (node == bones[k]) {
									bestArm = arm;
									bestBone = k;
								}
							}
						}
					}
					if (bestArm < 0) {
						continue;
					}
					Redirect redirect;
					redirect.skin.reset(skin);
					redirect.index = i;
					redirect.original = skin->boneWorldTransforms[i];
					redirect.arm = bestArm;
					redirect.bone = bestBone;
					redirect.twist = bestBone == 1 ? 0.5f : 0.0f;
					if (redirect.original) {
						redirect.originalValue = *redirect.original;
					} else {
						// no transform from the game: the rest pose relation to the arm bone
						const auto& arm = state.arms[bestArm];
						const auto* bone = bestBone == 0 ? arm.upper.node.get() : (bestBone == 1 ? arm.fore.node.get() : arm.hand.node.get());
						redirect.originalValue = skin->bones[nearest]->world * (data->GetBoneDataSkinToBone(nearest) * data->GetBoneDataSkinToBone(i).Invert());
						redirect.fixed = bone->world.Invert() * redirect.originalValue;
					}
					redirect.own = std::make_unique<NiTransform>(redirect.originalValue);
					state.redirects.push_back(std::move(redirect));
					++found;
				}
				if (missing > found) {
					logs::debug("Mesh {}: {} of {} bones without a node aren't on an arm", a_geometry->name.c_str(), missing - found, missing);
				}
				if (found) {
					++meshes;
					logs::debug("Mesh {} has {} bone(s) without a node, they follow the posed arm", a_geometry->name.c_str(), found);
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			if (meshes) {
				logs::debug("{} skin bone(s) in {} mesh(es) follow the posed arms, {} of them a finger or twist bone each", state.redirects.size(), meshes, joints);
			}
		}

		void DropRedirects()
		{
			for (auto& redirect : state.redirects) {
				if (redirect.skin && redirect.skin->boneWorldTransforms &&
					redirect.skin->boneWorldTransforms[redirect.index] == redirect.own.get()) {
					redirect.skin->boneWorldTransforms[redirect.index] = redirect.original;
				}
			}
			state.redirects.clear();
		}

		bool SetupArm(Side a_side, bool a_female)
		{
			auto&      arm = state.arms[a_side];
			const char s = a_side == kLeft ? 'L' : 'R';
			auto*      hand = Bone(state.root.get(), std::format("NPC {} Hand [{}Hnd]", s, s));
			auto*      fore = Ancestor(hand, std::format("NPC {} Forearm [{}Lar]", s, s));
			auto*      upper = Ancestor(fore, std::format("NPC {} UpperArm [{}Uar]", s, s));
			if (!hand || !fore || !upper) {
				logs::warn("The {} arm of the player's skeleton wasn't found", a_side == kLeft ? "left" : "right");
				return false;
			}
			arm.hand.node.reset(hand);
			arm.fore.node.reset(fore);
			arm.upper.node.reset(upper);
			for (int i = 0; i < 2; ++i) {
				arm.twist[i].node.reset(Find(fore, std::format("NPC {} ForearmTwist{} [{}Lt{}]", s, i + 1, s, i + 1)));
			}
			arm.upperTwist[0].node.reset(Find(upper, std::format("NPC {} UpperarmTwist1 [{}Ut1]", s, s)));
			arm.upperTwist[1].node.reset(Find(arm.upperTwist[0].node.get(), std::format("NPC {} UpperarmTwist2 [{}Ut2]", s, s)));
			arm.clavicle.node.reset(Ancestor(upper, std::format("NPC {} Clavicle [{}Clv]", s, s)));

			arm.hingeUpper = Normalized(kHingeUpper[a_female ? 1 : 0][a_side]);
			arm.hingeFore = Normalized(kHingeFore[a_female ? 1 : 0][a_side]);

			arm.fingers.clear();
			for (int finger = 0; finger < 5; ++finger) {
				for (int joint = 0; joint < 3; ++joint) {
					if (auto* node = Find(hand, std::format("NPC {} Finger{}{} [{}F{}{}]", s, finger, joint, s, finger, joint))) {
						auto& entry = arm.fingers.emplace_back();
						entry.joint.node.reset(node);
						entry.index = finger;
					}
				}
			}
			return true;
		}

		// the hips' place put back if the animation didn't replace ours
		bool HipsBack()
		{
			auto*      hips = state.legs[0].node.get();
			const bool ours = state.hipsWrote && hips && hips->local.translate == state.hipsWritten;
			if (ours) {
				hips->local.translate = state.hipsBase;
			}
			state.hipsWrote = false;
			return ours;
		}

		template <class F>
		void ForEachJoint(F&& a_func)
		{
			for (auto& joint : state.legs) {
				a_func(joint);
			}
			for (auto& joint : state.spine) {
				a_func(joint);
			}
			a_func(state.neck);
			a_func(state.head);
			for (auto& arm : state.arms) {
				a_func(arm.clavicle);
				a_func(arm.upper);
				a_func(arm.fore);
				a_func(arm.hand);
				for (auto& joint : arm.twist) {
					a_func(joint);
				}
				for (auto& joint : arm.upperTwist) {
					a_func(joint);
				}
				for (auto& finger : arm.fingers) {
					a_func(finger.joint);
				}
			}
		}

		// the joints of the clips' bones (after the arms and fingers were found)
		void FindClipBones()
		{
			state.clip.clear();
			const std::vector<Joint*> body{ &state.spine[0], &state.spine[1], &state.spine[2], &state.neck, &state.head };
			for (int i = 0; i < Clips::kBoneCount; ++i) {
				const int           side = Clips::Side(i);
				std::vector<Joint*> candidates = body;
				if (side >= 0) {
					auto& arm = state.arms[side];
					candidates = { &arm.clavicle, &arm.upper, &arm.fore, &arm.twist[0], &arm.twist[1], &arm.hand };
					for (auto& finger : arm.fingers) {
						candidates.push_back(&finger.joint);
					}
				}
				for (Joint* joint : candidates) {
					if (joint->node && joint->node->name == Clips::kBones[static_cast<std::size_t>(i)].name) {
						state.clip.push_back({ joint, side, i });
						break;
					}
				}
			}
		}

		// a node's world rotation after the clip's pose: turned along with the nearest bone above it that we turned
		NiMatrix3 TurnedWorld(const NiAVObject* a_node)
		{
			for (const auto* node = a_node; node; node = node->parent) {
				for (const auto& turned : state.turned) {
					if (turned.node == node) {
						return node == a_node ? turned.after : turned.after * turned.before.Transpose() * a_node->world.rotate;
					}
				}
			}
			return a_node->world.rotate;
		}

		// The upper body set to the clip's pose (by the weight), whatever animation plays. The spine, neck and head keep their place
		// relative to your 3D root (it only turns with your heading), the arms relative to the chest. Rotations only; every
		// joint is written once, then one update.
		void ApplyPose(const AnimClips::Pose& a_pose, float a_weight)
		{
			if (state.clip.empty() || !state.root || a_weight <= 0.0f) {
				return;
			}
			state.turned.clear();
			const NiMatrix3          root = state.root->world.rotate;
			std::optional<NiMatrix3> chest;
			for (const auto& bone : state.clip) {
				auto*            node = bone.joint->node.get();
				const NiMatrix3& rotate = a_pose[static_cast<std::size_t>(bone.index)];
				NiMatrix3        want;
				if (bone.side < 0) {
					want = root * rotate;
				} else {
					if (!chest && state.spine[2]) {
						chest = TurnedWorld(state.spine[2].node.get());
					}
					if (!chest) {
						break;  // no chest bone: the arms stay as the animation has them
					}
					want = *chest * rotate;
				}
				const NiMatrix3 before = node->world.rotate;
				const NiMatrix3 after = a_weight >= 1.0f ? want : M::Slerp(before, want, a_weight);
				const NiMatrix3 parent = node->parent ? TurnedWorld(node->parent) : M::Identity();
				bone.joint->Write(parent.Transpose() * after);
				state.turned.push_back({ node, before, after });
			}
			// one update from each topmost bone we turned (the spine's covers the arms)
			for (const auto& turned : state.turned) {
				bool top = true;
				for (const auto* node = turned.node->parent; node && top; node = node->parent) {
					top = std::ranges::none_of(state.turned, [&](const Turned& a_other) { return a_other.node == node; });
				}
				if (top) {
					RE::NiUpdateData context{};
					turned.node->Update(context);
				}
			}
		}

		// The lower body as the clip has it: whatever plays (idle variants,
		// fidgets) the hips and legs stay still. Local rotations, the hips' height; then one update from the hips.
		void ApplyLegs(const AnimClips::Legs& a_legs, float a_weight)
		{
			if (!state.root || a_weight <= 0.0f) {
				return;
			}
			for (int i = 0; i < Clips::kLegCount; ++i) {
				auto& joint = state.legs[i];
				auto* node = joint.node.get();
				if (!node) {
					continue;
				}
				joint.Write(a_weight >= 1.0f ? a_legs.rotate[i] : M::Slerp(node->local.rotate, a_legs.rotate[i], a_weight));
				if (i == 0) {
					state.hipsBase = node->local.translate;
					node->local.translate = M::Lerp(node->local.translate, a_legs.hips, a_weight);
					state.hipsWritten = node->local.translate;
					state.hipsWrote = true;
				}
			}
			RE::NiUpdateData context{};
			if (state.legs[0]) {
				state.legs[0].node->Update(context);
			} else {
				state.root->Update(context);
			}
		}

		void UpdateRoot()
		{
			if (state.root) {
				RE::NiUpdateData context{};
				state.root->Update(context);
			}
		}

		NiPoint3 HandTarget(const HandGoal& a_goal, const Arm& a_arm)
		{
			return a_goal.palm - a_goal.rotation * (kPalmCenter * a_arm.hand.node->world.scale);
		}

		void Look(const Goals& a_goals)
		{
			if (!a_goals.lookAt || a_goals.lookWeight <= 0.0f || !state.head) {
				return;
			}
			auto turnTowards = [&](Joint& a_joint, float a_amount) {
				const NiPoint3 face = state.head.node->world.rotate * NiPoint3{ 0.0f, 1.0f, 0.0f };
				const NiPoint3 want = Normalized(*a_goals.lookAt - state.head.node->world.translate, face);
				const NiMatrix3 turn = M::Slerp(M::Identity(), M::Limit(M::Between(face, want), kMaxHeadTurn), a_amount);
				a_joint.WriteWorld(turn * a_joint.node->world.rotate);
				a_joint.Update();
			};
			const float weight = M::Clamp01(a_goals.lookWeight);
			if (state.neck) {
				turnTowards(state.neck, weight * kNeckShare);
			}
			turnTowards(state.head, weight);
		}

		void SolveArm(Arm& a_arm, const HandGoal& a_goal)
		{
			a_arm.twistAngle = 0.0f;
			const float w = M::Clamp01(a_goal.weight);
			if (w <= 0.0f) {
				return;
			}
			const NiPoint3  s = a_arm.upper.node->world.translate;
			const NiPoint3  e0 = a_arm.fore.node->world.translate;
			const NiPoint3  h0 = a_arm.hand.node->world.translate;
			const NiMatrix3 upperRot = a_arm.upper.node->world.rotate;
			const NiMatrix3 foreRot = a_arm.fore.node->world.rotate;
			const NiMatrix3 handRot = a_arm.hand.node->world.rotate;
			const float     a = Length(e0 - s);
			const float     b = Length(h0 - e0);
			if (a < 1e-3f || b < 1e-3f) {
				return;
			}

			// the elbow's hinge: the way it is bent right now (nothing changes when the hand is already where it should be)
			NiPoint3       hingeUpper = a_arm.hingeUpper;
			NiPoint3       hingeFore = a_arm.hingeFore;
			const NiPoint3 bend = Cross(e0 - s, h0 - e0);
			if (Length(bend) > std::sin(4.0f * M::kDegrees) * a * b) {
				const NiPoint3 n = Normalized(bend);
				hingeUpper = Normalized(upperRot.Transpose() * n);
				hingeFore = Normalized(foreRot.Transpose() * n);
			}

			// wrist position, inside the arm's reach
			NiPoint3       t = M::Lerp(h0, HandTarget(a_goal, a_arm), w);
			const NiPoint3 dir = Normalized(t - s);
			const float    dist = std::clamp(Length(t - s), std::abs(a - b) + 0.5f, (a + b) * 0.995f);
			t = s + dir * dist;

			// elbow: on the side the clip has it
			const NiPoint3 pole = Normalized(M::Perpendicular(e0 - s, dir), { 0.0f, 0.0f, -1.0f });
			const float    cosine = std::clamp((a * a + dist * dist - b * b) / (2.0f * a * dist), -1.0f, 1.0f);
			const float    sine = std::sqrt(1.0f - cosine * cosine);
			const NiPoint3 e = s + (dir * cosine + pole * sine) * a;

			NiPoint3 normal = Cross(e - s, t - e);
			normal = Length(normal) > 1e-4f * a * b ? Normalized(normal) : Normalized(upperRot * hingeUpper);

			// upper arm and forearm turn about the elbow hinge only
			const NiPoint3 upperAlong = Normalized(upperRot.Transpose() * (e0 - s));
			a_arm.upper.WriteWorld(M::Align(upperAlong, hingeUpper, Normalized(e - s), normal));
			a_arm.upper.Update();

			const NiPoint3 elbow = a_arm.fore.node->world.translate;
			const NiPoint3 foreAlong = Normalized(foreRot.Transpose() * (h0 - e0));
			const NiMatrix3 foreNew = M::Align(foreAlong, hingeFore, Normalized(t - elbow), normal);
			a_arm.fore.WriteWorld(foreNew);
			a_arm.fore.Update();

			// hand: from the animated wrist bend towards the goal rotation, within what a wrist can do
			const NiMatrix3 relAnimated = foreRot.Transpose() * handRot;
			const NiMatrix3 follow = foreNew * relAnimated;
			const NiMatrix3 change = M::Limit(a_goal.rotation * follow.Transpose(), kMaxWrist);
			const NiMatrix3 handNew = M::Slerp(M::Identity(), change, w) * follow;
			a_arm.hand.WriteWorld(handNew);
			a_arm.hand.Update();

			// part of the wrist twist goes up the forearm
			const NiMatrix3 twist = (foreNew.Transpose() * handNew) * relAnimated.Transpose();
			a_arm.twistAngle = M::Twist(twist, foreAlong);
			a_arm.foreAxis = Normalized(t - elbow);
			for (std::size_t i = 0; i < 2; ++i) {
				auto& joint = a_arm.twist[i];
				if (joint) {
					joint.WriteWorld(M::AxisAngle(a_arm.foreAxis, a_arm.twistAngle * kTwistShare[i]) * joint.node->world.rotate);
					joint.Update();
				}
			}
		}

		// The shoulder's skin hangs on the upper arm's two twist bones, which the clips don't have. Left as the game animates them they
		// went on with the idle animation under an arm that holds still: the shoulder turned by itself.
		void TurnShoulder(int a_side)
		{
			auto& arm = state.arms[a_side];
			if (state.clipWeight <= 0.0f || !arm.upperTwist[0] || !arm.upper.node->parent) {
				return;
			}
			const int       first = a_side == kRight ? Clips::kRightArm : Clips::kLeftArm;
			const NiMatrix3 rest = SkinSlots::Rest(first).rotate.Transpose() * SkinSlots::Rest(first + 1).rotate;
			const NiMatrix3 now = arm.upper.node->parent->world.rotate.Transpose() * arm.upper.node->world.rotate;
			const float     turned = M::Twist(rest.Transpose() * now, { 0.0f, 0.0f, 1.0f });
			for (std::size_t i = 0; i < 2; ++i) {
				auto& joint = arm.upperTwist[i];
				if (!joint) {
					break;
				}
				NiMatrix3 want = M::AxisAngle({ 1.0f, 0.0f, 0.0f }, turned * kUpperTwistShare[i]);
				if (i == 0) {
					want = M::ToMatrix(kUpperTwistRest[a_side]) * want;
				}
				joint.Write(state.clipWeight >= 1.0f ? want : M::Slerp(joint.node->local.rotate, want, state.clipWeight));
			}
			arm.upperTwist[0].Update();
		}

		void MoveRedirects()
		{
			for (auto& redirect : state.redirects) {
				if (!redirect.skin || !redirect.skin->boneWorldTransforms) {
					continue;
				}
				if (redirect.joint) {
					*redirect.own = redirect.joint->world;
					redirect.skin->boneWorldTransforms[redirect.index] = redirect.own.get();
					continue;
				}
				const auto& arm = state.arms[redirect.arm];
				const auto& node = redirect.bone == 0 ? arm.upper : (redirect.bone == 1 ? arm.fore : arm.hand);
				const auto& animated = arm.animated[redirect.bone];
				NiTransform own = node.node->world * (redirect.fixed ? *redirect.fixed : animated.Invert() * redirect.originalValue);
				if (redirect.twist > 0.0f && arm.twistAngle != 0.0f) {
					own.rotate = M::AxisAngle(arm.foreAxis, arm.twistAngle * redirect.twist) * own.rotate;
				}
				*redirect.own = own;
				redirect.skin->boneWorldTransforms[redirect.index] = redirect.own.get();
			}
		}

		// The game works out where a skinned mesh is (and leaves it out when the camera doesn't look there) from its
		// bones as the animation had them, before the pose: gloves and hands counted as hanging at the hips and vanished
		// with the camera close on the book. Every mesh of the body counts as reaching from the chest to the hands.
		// Meshes that came or went since (armor reloaded: a physics mod does that) are noticed on the way.
		void CoverMeshes()
		{
			if (!state.root) {
				return;
			}
			const NiPoint3 center = state.spine[2] ? state.spine[2].node->world.translate : state.root->world.translate + NiPoint3{ 0.0f, 0.0f, 95.0f * state.scale };
			const float    reach = 75.0f * state.scale;
			if (!std::isfinite(center.x + center.y + center.z)) {
				return;
			}
			const auto cover = [&](RE::NiBound& a_bound) {
				const float off = Length(a_bound.center - center);
				if (!std::isfinite(off) || off + reach > a_bound.radius) {
					const float wide = std::isfinite(off) && a_bound.radius > 0.0f ? std::min(off + a_bound.radius, 400.0f) : 0.0f;
					a_bound.center = center;
					a_bound.radius = std::max(reach, wide);
				}
			};
			std::uint64_t meshes = 1;
			RE::BSVisit::TraverseScenegraphGeometries(state.root.get(), [&](RE::BSGeometry* a_geometry) {
				if (const auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get()) {
					meshes += (reinterpret_cast<std::uintptr_t>(skin) >> 4) * 0x9E3779B97F4A7C15ull;
					cover(a_geometry->worldBound);
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			cover(state.root->worldBound);
			if (state.meshes != 0 && state.meshes != meshes) {
				state.meshesChanged = true;
			}
			state.meshes = meshes;
		}
	}

	bool MeshesChanged()
	{
		return state.ready && state.meshesChanged;
	}

	bool Setup(RE::Actor* a_player)
	{
		Release();
		auto* root = a_player ? a_player->Get3D(false) : nullptr;
		if (!root) {
			return false;
		}
		state.root.reset(root);
		auto*      base = a_player->GetActorBase();
		const bool female = base && base->GetSex() == RE::SEX::kFemale;
		const SkinNodes nodes(root);
		skinBones = SkinBones(root, nodes);
		if (!SetupArm(kLeft, female) || !SetupArm(kRight, female)) {
			skinBones.clear();
			Release();
			return false;
		}
		const std::array<const char*, 3> spine{ "NPC Spine [Spn0]", "NPC Spine1 [Spn1]", "NPC Spine2 [Spn2]" };
		for (std::size_t i = 0; i < 3; ++i) {
			state.spine[i].node.reset(Bone(root, spine[i]));
		}
		state.neck.node.reset(Bone(root, "NPC Neck [Neck]"));
		state.head.node.reset(Bone(root, "NPC Head [Head]"));
		for (std::size_t i = 0; i < state.legs.size(); ++i) {
			state.legs[i].node.reset(Bone(root, Clips::kLegs[i].name));
		}
		skinBones.clear();
		FindClipBones();
		FindRedirects(nodes);
		state.scale = root->world.scale > 0.0f ? root->world.scale : 1.0f;
		state.meshes = 0;
		state.meshesChanged = false;
		state.ready = true;
		state.lateLogged = false;
		state.motionLogged = false;
		logs::info("The body is ready ({}): fingers {}/{}, forearm twist bones {}/{}, {} of the animations' {} bones", female ? "female" : "male",
			state.arms[0].fingers.size(), state.arms[1].fingers.size(), (state.arms[0].twist[0] ? 1 : 0) + (state.arms[0].twist[1] ? 1 : 0),
			(state.arms[1].twist[0] ? 1 : 0) + (state.arms[1].twist[1] ? 1 : 0), state.clip.size(), Clips::kBoneCount);
		if (!state.arms[0].upperTwist[1] || !state.arms[1].upperTwist[1]) {
			logs::info("The skeleton has no twist bones in the upper arms");
		}
		return true;
	}

	void Release()
	{
		motion.Remember(state.root.get());
		DropRedirects();
		bool restored = HipsBack();
		ForEachJoint([&](Joint& a_joint) { restored |= a_joint.Release(); });
		state.clip.clear();
		state.turned.clear();
		for (auto& arm : state.arms) {
			arm.fingers.clear();
		}
		if (restored) {
			UpdateRoot();
		}
		motion.GiveBack();
		state.root.reset();
		state.ready = false;
	}

	bool Ready()
	{
		return state.ready;
	}

	RE::NiAVObject* SkinBone(const RE::NiSkinInstance* a_skin, std::uint32_t a_index)
	{
		if (a_skin->bones[a_index]) {
			return a_skin->bones[a_index];
		}
		const auto found = std::ranges::find_if(state.redirects, [&](const Redirect& a_redirect) { return a_redirect.skin.get() == a_skin && a_redirect.index == a_index; });
		return found != state.redirects.end() ? found->joint.get() : nullptr;
	}

	bool Uses(RE::NiAVObject* a_root)
	{
		return state.root.get() == a_root;
	}

	void BeginFrame(const AnimClips::Pose& a_pose, const AnimClips::Legs& a_legs, float a_weight, float a_legsWeight)
	{
		if (!state.ready) {
			return;
		}
		motion.Remember(state.root.get());
		bool restored = HipsBack();
		ForEachJoint([&](Joint& a_joint) { restored |= a_joint.Begin(); });
		if (restored) {
			UpdateRoot();
		}
		for (auto& arm : state.arms) {
			arm.animated = { arm.upper.node->world, arm.fore.node->world, arm.hand.node->world };
			arm.twistAngle = 0.0f;
		}
		// the redirected skin slots follow what the game animated (above); the IK starts from the clip's pose
		ApplyLegs(a_legs, M::Clamp01(a_legsWeight));
		state.clipWeight = M::Clamp01(a_weight);
		ApplyPose(a_pose, state.clipWeight);
		for (auto& redirect : state.redirects) {
			if (redirect.original && !redirect.fixed) {
				redirect.originalValue = *redirect.original;
			}
		}
	}

	void Apply(const Goals& a_goals)
	{
		if (!state.ready) {
			return;
		}
		Look(a_goals);
		for (int side = 0; side < 2; ++side) {
			SolveArm(state.arms[side], a_goals.hands[side]);
			TurnShoulder(side);
		}
		if (const float off = motion.GiveBack(); off > 1.0f && !state.motionLogged) {
			state.motionLogged = true;
			logs::debug("Weapons and other rigid meshes keep where they were drawn last ({:.1f} units off without that)", off);
		}
		MoveRedirects();
		CoverMeshes();
	}

	int Reassert()
	{
		if (!state.ready) {
			return 0;
		}
		int overwritten = 0;
		int posed = 0;
		ForEachJoint([&](Joint& a_joint) {
			if (!a_joint.node || !a_joint.wrote) {
				return;
			}
			++posed;
			if (!M::Same(a_joint.node->local.rotate, a_joint.written)) {
				a_joint.node->local.rotate = a_joint.written;
				++overwritten;
			}
		});
		if (overwritten == 0) {
			return 0;
		}
		motion.Remember(state.root.get());
		UpdateRoot();
		motion.GiveBack();
		MoveRedirects();
		CoverMeshes();
		if (!state.lateLogged) {
			state.lateLogged = true;
			logs::info("After the pose something animated {} of your {} posed bones again (another mod?): putting the pose back each frame",
				overwritten, posed);
		}
		return overwritten;
	}

	NiTransform HandWorld(Side a_side)
	{
		const auto* hand = state.arms[a_side].hand.node.get();
		return hand ? hand->world : NiTransform{};
	}

	float InThigh(Side a_side)
	{
		float deepest = 0.0f;
		for (const std::size_t leg : { kLeftThigh, kRightThigh }) {
			const auto* hip = state.legs[leg].node.get();
			const auto* knee = state.legs[leg + 1].node.get();
			const auto* hand = state.arms[a_side].hand.node.get();
			if (!hip || !knee || !hand) {
				continue;
			}
			const auto in = [&](const NiAVObject* a_bone) {
				deepest = std::max(deepest, MathUtil::LiftOver(a_bone->world.translate, hip->world.translate, knee->world.translate, kThighThick * state.scale));
			};
			in(hand);
			for (const auto& finger : state.arms[a_side].fingers) {
				if (finger.joint.node) {
					in(finger.joint.node.get());
				}
			}
		}
		return deepest / state.scale;
	}

	HandGoal OnThigh(Side a_side)
	{
		HandGoal    goal;
		const auto  leg = a_side == kLeft ? kLeftThigh : kRightThigh;
		const auto* hip = state.legs[leg].node.get();
		const auto* knee = state.legs[leg + 1].node.get();
		if (hip && knee) {
			std::tie(goal.palm, goal.rotation) = MathUtil::RestOn(hip->world.translate, knee->world.translate, (kThighThick + 1.0f) * state.scale,
				a_side == kLeft ? kPalmTilt : -kPalmTilt);
			goal.weight = 1.0f;
		}
		return goal;
	}

	float HandSize(Side a_side)
	{
		constexpr float kIndexBase = 8.773f;  // the male skeleton's index finger: this far from the hand bone
		const auto&     arm = state.arms[a_side];
		const auto*     hand = arm.hand.node.get();
		const float     body = state.root ? state.root->world.scale : 0.0f;
		if (!hand || body <= 0.0f) {
			return 1.0f;
		}
		float      size = hand->world.scale / body;
		const auto index = std::ranges::find(arm.fingers, 1, &Finger::index);
		if (index != arm.fingers.end() && index->joint.node) {
			size = Length(index->joint.node->world.translate - hand->world.translate) / body / kIndexBase;
		}
		return std::clamp(size, 0.6f, 1.4f);
	}
}
