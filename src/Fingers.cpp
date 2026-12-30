#include "Fingers.h"

#include "Body.h"
#include "FingerFit.h"
#include "MathUtil.h"
#include "Mesh.h"

namespace Fingers
{
	using namespace MathUtil;

	namespace
	{
		constexpr int kJoints = 3;  // of a finger

		int HandBone(int a_side) { return a_side == 1 ? Clips::kRightHand : Clips::kLeftHand; }

		struct Bone
		{
			NiTransform place;          // on the sheet
			int         finger{ -1 };   // (-1: the hand itself, or the thumb)
		};
		using Bones = std::unordered_map<const RE::NiAVObject*, Bone>;

		// the hand's bones and what hangs on them, as the pose has them
		void Collect(RE::NiAVObject* a_node, const Bone& a_bone, int a_hand, const AnimClips::Pose& a_pose, const NiMatrix3& a_toSheet, Bones& a_out)
		{
			a_out.emplace(a_node, a_bone);
			const auto node = a_node->AsNode();
			if (!node) {
				return;
			}
			for (const auto& child : node->GetChildren()) {
				if (!child) {
					continue;
				}
				Bone       bone{ Combine(a_bone.place, child->local), a_bone.finger };
				const int  index = AnimClips::Index(std::string_view(child->name.c_str(), child->name.size())) - a_hand - 1;
				if (index >= 0 && index < 5 * kJoints) {
					bone.place.rotate = a_toSheet * a_pose[static_cast<std::size_t>(a_hand + 1 + index)];
					bone.finger = index / kJoints - 1;
				}
				Collect(child.get(), bone, a_hand, a_pose, a_toSheet, a_out);
			}
		}

		// the forearm and all that hangs on it
		using Places = std::unordered_map<const RE::NiAVObject*, NiTransform>;
		void CollectArm(RE::NiAVObject* a_node, const NiTransform& a_place, const AnimClips::Pose& a_pose, const NiMatrix3& a_toBook, Places& a_out)
		{
			a_out.emplace(a_node, a_place);
			const auto node = a_node->AsNode();
			if (!node) {
				return;
			}
			for (const auto& child : node->GetChildren()) {
				if (!child) {
					continue;
				}
				auto place = Combine(a_place, child->local);
				if (const int index = AnimClips::Index(std::string_view(child->name.c_str(), child->name.size())); index >= 0) {
					place.rotate = a_toBook * a_pose[static_cast<std::size_t>(index)];
				}
				CollectArm(child.get(), place, a_pose, a_toBook, a_out);
			}
		}

		// what of a mesh is on the arm: posed, its triangles
		void AddMesh(RE::BSGeometry* a_geometry, const Places& a_bones, PageFit::Arm& a_arm)
		{
			using V = RE::BSGraphics::Vertex;
			const auto skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
			const auto partition = skin ? skin->skinPartition.get() : nullptr;
			if (!partition || !skin->skinData || !skin->bones || partition->numPartitions == 0) {
				return;
			}
			const auto buffer = partition->partitions[0].buffData;
			if (!buffer || !buffer->rawVertexData || !buffer->vertexDesc.HasFlag(V::VF_SKINNED)) {
				return;
			}
			std::vector<std::optional<NiTransform>> bones(skin->skinData->GetBoneCount());
			bool                                    any = false;
			for (std::uint32_t i = 0; i < bones.size(); ++i) {
				const auto* const bone = Body::SkinBone(skin, i);
				if (const auto found = a_bones.find(bone); bone && found != a_bones.end()) {
					bones[i] = Combine(found->second, skin->skinData->GetBoneDataSkinToBone(i));
					any = true;
				}
			}
			const std::size_t stride = Mesh::Stride(buffer->vertexDesc);
			const auto        skinning = buffer->vertexDesc.GetAttributeOffset(V::VA_SKINNING);
			if (!any || skinning + 12 > stride) {
				return;
			}
			constexpr std::uint32_t    kNone = 0xFFFFFFFF;
			std::vector<std::uint32_t> number(partition->vertexCount, kNone);  // in the arm's list
			for (std::uint32_t v = 0; v < partition->vertexCount; ++v) {
				const auto* at = buffer->rawVertexData + static_cast<std::size_t>(v) * stride;
				NiPoint3    from;
				std::memcpy(&from, at, sizeof(float) * 3);
				NiPoint3 place;
				float    all = 0.0f;
				float    known = 0.0f;
				for (int k = 0; k < 4; ++k) {
					const float weight = Mesh::Half(at + skinning + k * 2);
					const auto  index = at[skinning + 8 + k];
					if (!(weight > 0.0f)) {
						continue;
					}
					all += weight;
					if (index < bones.size() && bones[index]) {
						known += weight;
						place += (bones[index]->translate + bones[index]->rotate * (from * bones[index]->scale)) * weight;
					}
				}
				if (known > 0.0f && known >= all * 0.6f) {
					number[v] = static_cast<std::uint32_t>(a_arm.points.size());
					a_arm.points.push_back(place / known);
				}
			}
			for (std::uint32_t p = 0; p < partition->numPartitions; ++p) {
				const auto& part = partition->partitions[p];
				const auto* indices = part.buffData && part.buffData->rawIndexData ? part.buffData->rawIndexData : part.triList;
				for (std::size_t t = 0; indices && t < part.triangles; ++t) {
					std::array<std::uint32_t, 3> corners{};
					bool                         whole = true;
					for (std::size_t k = 0; k < 3; ++k) {
						const auto v = indices[t * 3 + k];
						corners[k] = v < number.size() ? number[v] : kNone;
						whole = whole && corners[k] != kNone;
					}
					if (whole) {
						a_arm.triangles.push_back(corners);
					}
				}
			}
		}

		void AddVertices(RE::BSGeometry* a_geometry, const Bones& a_bones, FingerFit::Hand& a_hand)
		{
			using V = RE::BSGraphics::Vertex;
			const auto skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
			const auto partition = skin ? skin->skinPartition.get() : nullptr;
			if (!partition || !skin->skinData || !skin->bones || partition->numPartitions == 0) {
				return;
			}
			const auto buffer = partition->partitions[0].buffData;
			if (!buffer || !buffer->rawVertexData || !buffer->vertexDesc.HasFlag(V::VF_SKINNED)) {
				return;
			}
			struct Skinned
			{
				const Bone* bone{ nullptr };
				NiTransform place;
			};
			std::vector<Skinned> skinned(skin->skinData->GetBoneCount());
			bool                 fingers = false;
			for (std::uint32_t i = 0; i < skinned.size(); ++i) {
				const auto* const bone = Body::SkinBone(skin, i);
				if (const auto found = a_bones.find(bone); bone && found != a_bones.end()) {
					skinned[i] = { &found->second, Combine(found->second.place, skin->skinData->GetBoneDataSkinToBone(i)) };
					fingers = fingers || found->second.finger >= 0;
				}
			}
			if (!fingers) {
				return;
			}
			const std::size_t stride = Mesh::Stride(buffer->vertexDesc);
			const auto        skinning = buffer->vertexDesc.GetAttributeOffset(V::VA_SKINNING);
			if (skinning + 12 > stride) {
				return;
			}
			for (std::uint32_t v = 0; v < partition->vertexCount; ++v) {
				const auto* at = buffer->rawVertexData + static_cast<std::size_t>(v) * stride;
				NiPoint3    from;
				std::memcpy(&from, at, sizeof(float) * 3);
				FingerFit::Vertex vertex;
				float             all = 0.0f;
				float             known = 0.0f;
				float             finger = 0.0f;
				for (int k = 0; k < 4; ++k) {
					const float weight = Mesh::Half(at + skinning + k * 2);
					const auto  index = at[skinning + 8 + k];
					if (!(weight > 0.0f)) {
						continue;
					}
					all += weight;
					if (index >= skinned.size() || !skinned[index].bone) {
						continue;
					}
					known += weight;
					const auto& bone = skinned[index].place;
					const auto  place = bone.translate + bone.rotate * (from * bone.scale);
					if (const int f = skinned[index].bone->finger; f >= 0) {
						vertex.with[f] += (place - a_hand.knuckles[f]) * weight;
						vertex.weight[f] += weight;
						finger += weight;
					} else {
						vertex.rest += place * weight;
					}
				}
				if (all <= 0.0f || finger < all * 0.5f || known <= 0.0f) {
					continue;
				}
				vertex.rest /= known;
				for (int f = 0; f < FingerFit::kFingers; ++f) {
					vertex.with[f] /= known;
					vertex.weight[f] /= known;
				}
				a_hand.vertices.push_back(vertex);
			}
		}
	}

	Turns Fit(RE::NiAVObject* a_root, int a_side, const AnimClips::Pose& a_pose, const Grip& a_grip)
	{
		Turns      result;
		const int  hand = HandBone(a_side);
		const auto node = a_root ? a_root->GetObjectByName(Clips::kBones[hand].name) : nullptr;
		if (!node || a_root->world.scale <= 0.0f) {
			return result;
		}
		Bone first;
		first.place.translate = a_grip.wrist;
		first.place.rotate = a_grip.rotate;
		first.place.scale = node->world.scale / a_root->world.scale;
		Bones bones;
		Collect(node, first, hand, a_pose, a_grip.rotate * a_pose[static_cast<std::size_t>(hand)].Transpose(), bones);
		FingerFit::Hand shape;
		for (int f = 0; f < FingerFit::kFingers; ++f) {
			const auto knuckle = node->GetObjectByName(Clips::kBones[hand + 1 + (f + 1) * kJoints].name);
			const auto found = bones.find(knuckle);
			if (!knuckle || found == bones.end()) {
				return result;
			}
			shape.knuckles[f] = found->second.place.translate;
		}
		RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
			AddVertices(a_geometry, bones, shape);
			return RE::BSVisit::BSVisitControl::kContinue;
		});
		const auto fitted = FingerFit::Solve(shape, a_grip.halfWidth, a_grip.halfHeight);
		for (int f = 0; f < FingerFit::kFingers; ++f) {
			result.turn[f] = a_grip.rotate.Transpose() * fitted.turn[f] * a_grip.rotate;
			result.any = result.any || fitted.angle[f] > 0.001f;
		}
		constexpr float kDegrees = 180.0f / 3.14159265f;
		if (result.any) {
			logs::debug("The {} hand's fingers came {:.2f} through the letter ({} vertices): turned back by {:.0f}, {:.0f}, {:.0f} and {:.0f} degrees, now {:.2f}",
				a_side == 1 ? "right" : "left", fitted.before, shape.vertices.size(), fitted.angle[0] * kDegrees, fitted.angle[1] * kDegrees,
				fitted.angle[2] * kDegrees, fitted.angle[3] * kDegrees, fitted.after);
		} else {
			logs::debug("The {} hand's fingers lie behind the letter ({} vertices, {:.2f})", a_side == 1 ? "right" : "left", shape.vertices.size(), fitted.before);
		}
		return result;
	}

	NiPoint3 FitLeftArm(RE::NiAVObject* a_root, const AnimClips::Pose& a_pose, const NiPoint3& a_wrist, const NiMatrix3& a_rotate)
	{
		const auto hand = a_root ? a_root->GetObjectByName(Clips::kBones[Clips::kLeftHand].name) : nullptr;
		constexpr int kForearm = Clips::kLeftHand - 3;  // (its two twist bones between them)
		static_assert(std::string_view(Clips::kBones[kForearm].name) == "NPC L Forearm [LLar]");
		// (some skeletons have more nodes on the way)
		RE::NiAVObject* fore = hand ? hand->parent : nullptr;
		NiTransform     way = hand ? hand->local : NiTransform{};
		while (fore && fore != a_root && std::string_view(fore->name.c_str(), fore->name.size()) != Clips::kBones[kForearm].name) {
			way = Combine(fore->local, way);
			fore = fore->parent;
		}
		if (!fore || fore == a_root || a_root->world.scale <= 0.0f) {
			return {};
		}
		const NiMatrix3 toBook = a_rotate * a_pose[static_cast<std::size_t>(Clips::kLeftHand)].Transpose();
		NiTransform     first;
		first.rotate = toBook * a_pose[static_cast<std::size_t>(kForearm)];
		first.scale = fore->world.scale / a_root->world.scale;
		first.translate = a_wrist - first.rotate * (way.translate * first.scale);
		Places places;
		CollectArm(fore, first, a_pose, toBook, places);
		PageFit::Arm arm;
		RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
			AddMesh(a_geometry, places, arm);
			return RE::BSVisit::BSVisitControl::kContinue;
		});
		const auto fitted = PageFit::Solve(arm);
		if (fitted.over > 0.0f || fitted.shift.z < 0.0f) {
			logs::debug("The left arm comes {:.2f} over the page's lower edge, the fingers to {:.2f} in front of it ({} vertices, {} triangles): the hand goes {:.2f} down, {:.2f} back",
				fitted.over, fitted.through, arm.points.size(), arm.triangles.size(), -fitted.shift.y, -fitted.shift.z);
		} else {
			logs::debug("The left arm stays clear of the page ({} vertices, {} triangles)", arm.points.size(), arm.triangles.size());
		}
		return fitted.shift;
	}

	void Apply(AnimClips::Pose& a_pose, int a_side, const Turns& a_turns, float a_amount)
	{
		if (!a_turns.any || a_amount <= 0.001f) {
			return;
		}
		const std::size_t hand = static_cast<std::size_t>(HandBone(a_side));
		const NiMatrix3   base = a_pose[hand];
		for (std::size_t f = 0; f < a_turns.turn.size(); ++f) {
			const NiMatrix3 turn = base * Slerp(NiMatrix3{}, a_turns.turn[f], a_amount) * base.Transpose();
			for (std::size_t joint = 0; joint < kJoints; ++joint) {
				auto& bone = a_pose[hand + 1 + (f + 1) * kJoints + joint];
				bone = turn * bone;
			}
		}
	}
}
