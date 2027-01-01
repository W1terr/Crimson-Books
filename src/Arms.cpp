#include "Arms.h"

#include "MathUtil.h"
#include "Mesh.h"
#include "SkinNodes.h"
#include "SkinSlots.h"

namespace Arms
{
	using namespace MathUtil;

	namespace
	{
		using Mesh::Partition;
		using Mesh::TriShape;
		using Vertex = RE::BSGraphics::Vertex;

		// Cut so far down the upper arm, from the shoulder joint: shoulder plates go with the body, and the cut itself stays out
		// of the picture (218 armors in all the reading animations)
		constexpr float         kCutAt = 5.0f;
		constexpr std::uint32_t kMostVertices = 65536;
		constexpr int           kFreeAfter = 8;    // frames
		constexpr int           kLookEvery = 6;    // ... for newly loaded meshes

		struct Piece
		{
			RE::NiPointer<RE::BSGeometry>      geometry;
			RE::NiPointer<RE::NiSkinInstance>  skin;
			RE::NiPointer<RE::NiSkinPartition> game;  // its own triangles
			RE::NiPointer<RE::NiSkinPartition> ours;  // ... those of the arms
			std::size_t*                       block{ nullptr };
			std::vector<TriShape*>             shapes;
			bool                               hidden{ false };
			bool                               told{ false };
			int                                frames{ kFreeAfter };
		};
		std::vector<Piece> pieces;
		std::vector<Piece> garbage;
		bool               on{ false };
		int                look{ 0 };

		bool OnArm(const RE::NiAVObject* a_node)
		{
			for (auto node = a_node; node; node = node->parent) {
				const std::string_view name{ node->name.c_str(), node->name.size() };
				if (name.starts_with("NPC L UpperArm [") || name.starts_with("NPC R UpperArm [")) {
					return true;
				}
			}
			return false;
		}

		// a bone of the hand or the forearm by its name
		bool HandName(std::string_view a_name)
		{
			return (a_name.starts_with("NPC L ") || a_name.starts_with("NPC R ")) && (a_name.contains("Hand") || a_name.contains("Finger") || a_name.contains("Forearm"));
		}

		void FreeShapes(Piece& a_piece)
		{
			for (auto& shape : a_piece.shapes) {
				Mesh::FreeShape(shape);
			}
			a_piece.shapes.clear();
		}

		void Free(Piece& a_piece)
		{
			Mesh::FreePartition(a_piece.ours);
			FreeShapes(a_piece);
			if (a_piece.block) {
				RE::free(a_piece.block);
				a_piece.block = nullptr;
			}
		}

		// Our triangle lists as whole as the game's. Another mod (physics) may have copied or kept the skin while it was cut and
		// put it back on the body much later: were ours emptied by then, the body would be gone.
		void MakeWhole(Piece& a_piece)
		{
			auto* const parts = reinterpret_cast<Partition*>(a_piece.block + 1);
			for (std::uint32_t i = 0; i < a_piece.game->numPartitions && i < *a_piece.block; ++i) {
				parts[i].buffData = a_piece.game->partitions[i].buffData;
			}
		}

		void GiveBack(Piece& a_piece)
		{
			if (a_piece.hidden) {
				a_piece.geometry->SetAppCulled(false);
			}
			if (a_piece.ours) {
				// (the mesh may have another skin by now that still has our triangles)
				for (auto* const skin : { a_piece.skin.get(), a_piece.geometry->GetGeometryRuntimeData().skinInstance.get() }) {
					if (skin && skin->skinPartition == a_piece.ours) {
						skin->skinPartition = a_piece.game;
					}
				}
				MakeWhole(a_piece);
				garbage.push_back(std::move(a_piece));
			}
		}

		// the game's own triangles, should these be ours (a copy of a skin that was cut)
		RE::NiSkinPartition* GameOwn(RE::NiSkinPartition* a_partition)
		{
			for (const auto* list : { &pieces, &garbage }) {
				for (const auto& piece : *list) {
					if (piece.ours && piece.ours.get() == a_partition) {
						return piece.game.get();
					}
				}
			}
			return a_partition;
		}

		enum class Cut
		{
			kAll,   // nothing but arm
			kSome,
			kNone,
			kUnknown  // another kind of mesh
		};

		// how much every vertex belongs to an arm, below the cut
		struct Bone
		{
			bool        arm{ false };
			bool        shoulder{ false };  // the upper arm, its twist bones, the clavicle: above the cut or below?
			int         side{ 0 };
		};

		std::vector<char> ArmVertices(const TriShape& a_shape, std::size_t a_count, const std::vector<Bone>& a_bones,
			const std::array<std::optional<NiTransform>, 2>& a_upper)
		{
			const std::size_t stride = Mesh::Stride(a_shape.vertexDesc);
			const auto        skinning = a_shape.vertexDesc.GetAttributeOffset(Vertex::VA_SKINNING);
			std::vector<char> result(a_count);
			for (std::size_t v = 0; v < a_count; ++v) {
				const auto*          at = a_shape.rawVertexData + v * stride;
				float                sum = 0.0f;
				float                arm = 0.0f;
				std::array<float, 2> shoulder{};
				for (int k = 0; k < 4; ++k) {
					const float weight = Mesh::Half(at + skinning + k * 2);
					const auto  bone = at[skinning + 8 + k];
					if (weight > 0.0f && bone < a_bones.size()) {
						sum += weight;
						arm += a_bones[bone].arm ? weight : 0.0f;
						shoulder[a_bones[bone].side] += a_bones[bone].shoulder ? weight : 0.0f;
					}
				}
				bool keep = sum > 0.0f && arm >= sum * 0.5f;
				for (int side = 0; side < 2 && keep; ++side) {
					if (a_upper[side] && shoulder[side] > sum * 0.5f) {
						NiPoint3 place;
						std::memcpy(&place, at, sizeof(float) * 3);  // (full floats in every mesh of the game, whatever its flag says)
						const auto& bone = *a_upper[side];
						keep = (bone.translate + bone.rotate * (place * bone.scale)).z >= kCutAt;
					}
				}
				result[v] = keep;
			}
			return result;
		}

		// the skin's triangles without those that aren't an arm's
		Cut Trim(Piece& a_piece, const std::vector<Bone>& a_bones, const SkinNodes& a_nodes)
		{
			const auto& skin = *a_piece.skin;
			const auto  game = a_piece.game.get();
			const auto  count = game->numPartitions;
			if (count == 0 || count > 256 || game->partitions.size() != count) {
				return Cut::kUnknown;
			}
			// where the cut is, from the mesh's own space
			std::array<std::optional<NiTransform>, 2> upper;
			for (std::uint32_t i = 0; i < a_bones.size(); ++i) {
				const std::string_view name{ a_nodes.Has(skin.bones[i]) ? skin.bones[i]->name.c_str() : "" };
				if (name.starts_with("NPC L UpperArm [") || name.starts_with("NPC R UpperArm [")) {
					upper[a_bones[i].side] = skin.skinData->GetBoneDataSkinToBone(i);
				}
			}

			std::vector<std::vector<std::uint16_t>>            lists(count);
			std::unordered_map<const std::uint8_t*, std::vector<char>> flags;  // (the partitions share their vertices)
			std::unordered_set<const TriShape*>                seen;
			std::size_t                                        kept = 0;
			std::size_t                                        all = 0;
			for (std::uint32_t i = 0; i < count; ++i) {
				const auto& part = game->partitions[i];
				const auto* shape = part.buffData;
				if (part.triangles == 0) {
					continue;
				}
				const auto* indices = shape && shape->rawIndexData ? shape->rawIndexData : part.triList;
				if (!shape || !shape->rawVertexData || !shape->vertexBuffer || !shape->indexBuffer || !indices || !seen.insert(shape).second) {
					return Cut::kUnknown;
				}
				const auto stride = Mesh::Stride(shape->vertexDesc);
				const auto skinning = shape->vertexDesc.GetAttributeOffset(Vertex::VA_SKINNING);
				if (!shape->vertexDesc.HasFlag(Vertex::VF_SKINNED) || skinning + 12 > stride) {
					return Cut::kUnknown;
				}
				REX::W32::D3D11_BUFFER_DESC vertices{};
				REX::W32::D3D11_BUFFER_DESC triangles{};
				shape->vertexBuffer->GetDesc(&vertices);
				shape->indexBuffer->GetDesc(&triangles);
				const std::size_t corners = static_cast<std::size_t>(part.triangles) * 3;
				if (triangles.byteWidth < corners * sizeof(std::uint16_t)) {
					return Cut::kUnknown;
				}
				auto& list = lists[i];
				list.assign(indices, indices + corners);
				const std::size_t used = static_cast<std::size_t>(*std::ranges::max_element(list)) + 1;
				if (used > vertices.byteWidth / stride || used > kMostVertices) {
					return Cut::kUnknown;
				}
				auto& arm = flags[shape->rawVertexData];
				if (arm.size() < used) {
					arm = ArmVertices(*shape, used, a_bones, upper);
				}
				for (std::size_t t = 0; t < corners; t += 3) {
					++all;
					if (arm[list[t]] && arm[list[t + 1]] && arm[list[t + 2]]) {
						++kept;
					} else {
						list[t + 1] = list[t + 2] = list[t];  // (no size: not drawn, and every count stays as it was)
					}
				}
			}
			if (kept == 0 || kept == all) {
				return kept == 0 ? Cut::kNone : Cut::kAll;
			}

			a_piece.block = static_cast<std::size_t*>(RE::malloc(sizeof(std::size_t) + count * sizeof(Partition)));
			auto* const ours = static_cast<RE::NiSkinPartition*>(RE::malloc(sizeof(RE::NiSkinPartition)));
			if (!a_piece.block || !ours) {
				RE::free(ours);
				return Cut::kUnknown;
			}
			*a_piece.block = count;
			auto* parts = reinterpret_cast<Partition*>(a_piece.block + 1);
			std::memcpy(static_cast<void*>(parts), game->partitions.data(), count * sizeof(Partition));
			std::memcpy(static_cast<void*>(ours), static_cast<const void*>(game), sizeof(RE::NiSkinPartition));
			*reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::uint8_t*>(ours) + 8) = 0;  // (nobody holds it yet)
			std::memcpy(static_cast<void*>(&ours->partitions), &parts, sizeof(void*));
			a_piece.ours.reset(ours);
			for (std::uint32_t i = 0; i < count; ++i) {
				if (lists[i].empty()) {
					continue;
				}
				auto* const buffer = Mesh::MakeBuffer(lists[i].data(), lists[i].size() * sizeof(std::uint16_t), REX::W32::D3D11_BIND_INDEX_BUFFER);
				auto* const shape = buffer ? static_cast<TriShape*>(RE::malloc(sizeof(TriShape))) : nullptr;
				if (!shape) {
					if (buffer) {
						buffer->Release();
					}
					return Cut::kUnknown;
				}
				std::memcpy(static_cast<void*>(shape), static_cast<const void*>(parts[i].buffData), sizeof(TriShape));
				shape->vertexBuffer->AddRef();
				shape->indexBuffer = buffer;
				shape->refCount = 1;
				parts[i].buffData = shape;
				a_piece.shapes.push_back(shape);
			}
			return Cut::kSome;
		}

		Cut Look(Piece& a_piece, const SkinNodes& a_nodes)
		{
			const auto skin = a_piece.skin.get();
			if (!skin) {
				return OnArm(a_piece.geometry.get()) ? Cut::kAll : Cut::kNone;
			}
			if (!skin->skinData || !skin->bones) {
				return Cut::kNone;
			}
			std::vector<Bone> bones(skin->skinData->GetBoneCount());
			std::size_t       arm = 0;
			bool              shoulder = false;
			bool              hand = false;
			for (std::uint32_t i = 0; i < bones.size(); ++i) {
				const auto* node = skin->bones[i];
				if (!a_nodes.Has(node)) {
					continue;
				}
				const std::string_view name{ node->name.c_str(), node->name.size() };
				bones[i].arm = OnArm(node) || HandName(name);  // (a piece may bring bones of its own)
				hand = hand || HandName(name);
				bones[i].side = name.starts_with("NPC R ") ? 1 : 0;
				bones[i].shoulder = name.starts_with("NPC ") && (name.contains("UpperArm") || name.contains("Upperarm") || name.contains("Clavicle"));
			}
			// Slots without a node (fingers, twist bones: the skeleton has none for them, see Body.cpp) go with the one nearest to
			// them in the mesh's own rest pose, unless they lie on a joint of the arm themselves. Taken for "not an arm" the hands
			// weren't drawn.
			std::size_t without = 0;
			const bool  named = std::any_of(skin->bones, skin->bones + bones.size(), [](const RE::NiAVObject* a_node) { return a_node != nullptr; });
			for (std::uint32_t i = 0; i < bones.size(); ++i) {
				if (a_nodes.Has(skin->bones[i])) {
					continue;
				}
				++without;
				const NiPoint3 at = skin->skinData->GetBoneDataSkinToBone(i).Invert().translate;
				if (const int joint = SkinSlots::ByRest(at, named ? SkinSlots::kOnJoint : SkinSlots::kOnArm); joint >= 0) {
					const int first = Clips::Side(joint) == 1 ? Clips::kRightArm : Clips::kLeftArm;
					bones[i] = { true, joint == first + 1, Clips::Side(joint) };
					hand = hand || joint > first + 1;
					continue;
				}
				float best = FLT_MAX;
				for (std::uint32_t j = 0; j < bones.size(); ++j) {
					if (!a_nodes.Has(skin->bones[j])) {
						continue;
					}
					if (const float away = (skin->skinData->GetBoneDataSkinToBone(j).Invert().translate - at).Length(); away < best) {
						best = away;
						bones[i] = bones[j];
					}
				}
			}
			for (const auto& bone : bones) {
				arm += bone.arm;
				shoulder = shoulder || bone.shoulder;
			}
			if (without > 0) {
				logs::debug("1st person: {} has {} of {} bones without a node; {} are an arm's", a_piece.geometry->name.c_str(), without, bones.size(), arm);
			}
			if (arm == 0) {
				return Cut::kNone;
			}
			if (arm == bones.size() && !shoulder) {
				return Cut::kAll;  // gloves, bracers, rings
			}
			const auto cut = a_piece.game ? Trim(a_piece, bones, a_nodes) : Cut::kUnknown;
			if (cut == Cut::kUnknown) {
				// (rather too much of the body than no hands)
				const bool whole = hand || arm * 2 > bones.size();
				logs::warn("1st person: {} can't be cut, it is {}", a_piece.geometry->name.c_str(), whole ? "drawn whole" : "not drawn");
				return whole ? Cut::kAll : Cut::kNone;
			}
			return cut;
		}
	}

	bool On() { return on; }

	void Only(RE::NiAVObject* a_body)
	{
		if (on && --look > 0) {
			for (const auto& piece : pieces) {
				if (piece.hidden && !piece.geometry->GetAppCulled()) {
					piece.geometry->SetAppCulled(true);
				}
			}
			return;
		}
		look = kLookEvery;
		const auto            from = std::chrono::steady_clock::now();
		std::array<int, 4>    counts{};
		std::vector<Piece>    next;
		const SkinNodes       nodes(a_body);
		RE::BSVisit::TraverseScenegraphGeometries(a_body, [&](RE::BSGeometry* a_geometry) {
			const auto skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
			auto*      partition = skin ? skin->skinPartition.get() : nullptr;
			const auto known = std::ranges::find_if(pieces, [&](const Piece& a_piece) { return a_piece.geometry.get() == a_geometry; });
			if (known != pieces.end()) {
				if (known->skin.get() == skin && (known->ours ? known->ours.get() : known->game.get()) == partition) {
					if (known->hidden) {
						a_geometry->SetAppCulled(true);
					}
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				GiveBack(*known);  // (changed by somebody meanwhile)
				pieces.erase(known);
			}
			if (a_geometry->GetAppCulled()) {
				return RE::BSVisit::BSVisitControl::kContinue;
			}
			if (skin) {
				partition = skin->skinPartition.get();
				if (auto* const own = GameOwn(partition); own != partition) {
					logs::debug("1st person: {} came back with a skin that was cut already", a_geometry->name.c_str());
					skin->skinPartition.reset(own);
					partition = own;
				}
			}
			Piece piece;
			piece.geometry.reset(a_geometry);
			piece.skin.reset(skin);
			piece.game.reset(partition);
			const auto cut = Look(piece, nodes);
			++counts[static_cast<std::size_t>(cut)];
			if (cut == Cut::kSome) {
				skin->skinPartition = piece.ours;
			} else if (piece.ours || piece.block) {
				Free(piece);
			}
			if (cut == Cut::kNone) {
				a_geometry->SetAppCulled(true);
				piece.hidden = true;
			}
			next.push_back(std::move(piece));
			return RE::BSVisit::BSVisitControl::kContinue;
		});
		if (!next.empty()) {
			logs::debug("1st person, only the arms are drawn: {} meshes cut, {} whole, {} not drawn ({:.1f} ms)", counts[static_cast<std::size_t>(Cut::kSome)],
				counts[static_cast<std::size_t>(Cut::kAll)], counts[static_cast<std::size_t>(Cut::kNone)],
				std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - from).count());
			std::ranges::move(next, std::back_inserter(pieces));
		}
		on = true;
	}

	void Whole()
	{
		on = false;
		for (auto& piece : pieces) {
			GiveBack(piece);
		}
		pieces.clear();
	}

	void Tick()
	{
		std::erase_if(garbage, [](Piece& a_old) {
			if (a_old.frames > 0 && --a_old.frames > 0) {
				return false;
			}
			FreeShapes(a_old);
			if (a_old.ours->GetRefCount() > 1) {
				// (somebody else has it: it stays, whole, as long as that lasts)
				if (!std::exchange(a_old.told, true)) {
					logs::info("1st person: another mod kept a copy of the body's mesh {}: it stays whole", a_old.geometry->name.c_str());
				}
				return false;
			}
			Free(a_old);
			return true;
		});
	}
}
