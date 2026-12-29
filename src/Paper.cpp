#include "Paper.h"

#include "MathUtil.h"
#include "Mesh.h"
#include "PaperMesh.h"
#include "PaperSheet.h"

namespace Paper
{
	using namespace MathUtil;
	namespace W = REX::W32;

	namespace
	{
		using Mesh::Half;
		using Mesh::MakeBuffer;
		using Mesh::Partition;
		using Mesh::TriShape;
		using Vertex = RE::BSGraphics::Vertex;

		constexpr auto  kModel = "CrimsonBooks\\PaperBones.nif";
		constexpr int   kSides = 2;
		constexpr int   kFreeAfter = 8;       // frames
		constexpr float kLoose = 0.55f;       // unfolded this far the paper starts to move
		constexpr float kBreezeMost = 80.0f;  // units a second, in a storm
		constexpr float kDraft = 45.0f;       // ... and always a little, indoors too: the hand and the breath are never still
		constexpr const char* kFront = "Base Page1";

		// our skin partition: one, all bones, the letter's vertices hung on them; all of its memory is ours
		struct Skin
		{
			RE::NiPointer<RE::NiSkinPartition> partition;
			std::size_t*                       block{ nullptr };
			TriShape*                          shape{ nullptr };
			std::vector<void*>                 lists;
		};

		// one side of the letter
		struct Side
		{
			RE::NiPointer<RE::BSGeometry>      geometry;  // the letter's
			RE::NiPointer<RE::BSGeometry>      donor;     // of our bones' model
			RE::NiPointer<RE::NiSkinInstance>  own;       // the letter's skin
			RE::NiPointer<RE::NiSkinPartition> donorPart;
			std::uint16_t                      triangles{ 0 };
			std::uint16_t                      vertices{ 0 };
			Skin                               skin;
			std::vector<NiPoint3>              places;  // its vertices on the unfolded letter
			std::size_t                        stride{ 0 };
		};

		struct State
		{
			RE::NiPointer<RE::NiAVObject>                                model;  // the letter's model this belongs to
			bool                                                         failed{ false };
			RE::NiPointer<RE::NiAVObject>                                root;   // our bones' model
			RE::NiPointer<RE::NiNode>                                    paper;  // its node with the bones
			std::array<RE::NiPointer<RE::NiAVObject>, PaperMesh::kBones> bones;
			std::array<RE::NiAVObject*, 4>                               fold{};      // the letter's own bones
			std::array<NiTransform, 4>                                   unfolded{};  // ... unfolded, undone
			std::vector<Side>                                            sides;
			PaperSheet                                                   sheet;
			Held                                                         held;  // this frame
			float                                                        weight{ 0.0f };
		};
		std::array<State, 2> states;  // the letter's sheets
		float                clock{ 0.0f };
		std::atomic<bool> both{ false };  // the letter in the hands has text on both sides

		struct Garbage
		{
			State old;
			int   frames{ kFreeAfter };
		};
		std::vector<Garbage> garbage;

		NiTransform InModel(const RE::NiAVObject* a_node, const RE::NiAVObject* a_model)
		{
			NiTransform result;
			for (auto node = a_node; node && node != a_model; node = node->parent) {
				result = Combine(node->local, result);
			}
			return result;
		}

		NiTransform Undone(const NiTransform& a_transform) { return ToLocal(a_transform, NiTransform{}); }

		NiPoint3 Moved(const NiTransform& a_transform, const NiPoint3& a_point)
		{
			return a_transform.translate + a_transform.rotate * (a_point * a_transform.scale);
		}

		// (weights and texture coordinates: nothing near the ends of what a half holds)
		void PutHalf(std::uint8_t* a_at, float a_value)
		{
			const float size = std::abs(a_value);
			int         bits = 0;
			if (size >= 6.103515625e-5f) {
				int         exponent = 0;
				const float fraction = std::frexp(size, &exponent);  // 0.5 .. 1
				bits = std::min(((exponent + 14) << 10) + static_cast<int>(std::lround((fraction * 2.0f - 1.0f) * 1024.0f)), 0x7BFF);
			} else {
				bits = static_cast<int>(std::lround(std::ldexp(size, 24)));
			}
			const auto half = static_cast<std::uint16_t>(bits | (a_value < 0.0f ? 0x8000 : 0));
			std::memcpy(a_at, &half, 2);
		}

		template <class T>
		T* List(Skin& a_skin, std::size_t a_count)
		{
			auto* const list = static_cast<T*>(RE::malloc(sizeof(T) * a_count));
			if (list) {
				std::memset(static_cast<void*>(list), 0, sizeof(T) * a_count);
				a_skin.lists.push_back(list);
			}
			return list;
		}

		void Free(Skin& a_skin)
		{
			Mesh::FreePartition(a_skin.partition);
			Mesh::FreeShape(a_skin.shape);
			for (auto* const list : a_skin.lists) {
				RE::free(list);
			}
			a_skin.lists.clear();
			if (a_skin.block) {
				RE::free(a_skin.block);
				a_skin.block = nullptr;
			}
		}

		void Free(State& a_state)
		{
			for (auto& side : a_state.sides) {
				const auto skin = side.donor ? side.donor->GetGeometryRuntimeData().skinInstance.get() : nullptr;
				if (skin && side.donorPart && skin->skinPartition.get() == side.skin.partition.get()) {
					skin->skinPartition = side.donorPart;
				}
				Free(side.skin);
			}
			a_state = {};
		}

		// The letter's side hung on our bones: its vertices where the unfolded letter has them (its own bones are set so right
		// now), with those between them, and four of our bones each. Returns why it can't, nullptr if it can.
		const char* Hang(Side& a_side, RE::BSGeometry* a_geometry, RE::BSGeometry* a_donor, const RE::NiAVObject* a_model)
		{
			const auto own = a_geometry->GetGeometryRuntimeData().skinInstance.get();
			const auto from = own ? own->skinPartition.get() : nullptr;
			const auto data = own ? own->skinData.get() : nullptr;
			const auto donor = a_donor->GetGeometryRuntimeData().skinInstance.get();
			const auto donorPart = donor ? donor->skinPartition.get() : nullptr;
			if (!from || !data || !own->bones || from->numPartitions != 1 || !donorPart || donorPart->numPartitions != 1) {
				return "another kind of skin";
			}
			const auto& source = from->partitions[0];
			const auto* buffer = source.buffData;
			const auto* indices = buffer && buffer->rawIndexData ? buffer->rawIndexData : source.triList;
			if (!buffer || !buffer->rawVertexData || !indices) {
				return "its vertices aren't kept";
			}
			const auto          desc = buffer->vertexDesc;
			const std::size_t   stride = (std::bit_cast<std::uint64_t>(desc) & 0xF) * 4;
			const std::uint32_t count = from->vertexCount;
			const std::uint32_t skinning = desc.GetAttributeOffset(Vertex::VA_SKINNING);
			if (!desc.HasFlag(Vertex::VF_VERTEX) || !desc.HasFlag(Vertex::VF_SKINNED) || skinning < 16 || skinning + 12 > stride || count < 3 || count > 8000 ||
				source.triangles == 0 || source.triangles > 8000) {
				return "another vertex format";
			}
			std::vector<std::uint16_t> triangles(indices, indices + static_cast<std::size_t>(source.triangles) * 3);
			if (std::ranges::any_of(triangles, [&](std::uint16_t a_index) { return a_index >= count; })) {
				return "its triangles don't fit its vertices";
			}

			std::vector<NiTransform> bones(data->GetBoneCount());
			for (std::uint32_t i = 0; i < bones.size(); ++i) {
				if (own->bones[i]) {
					bones[i] = Combine(InModel(own->bones[i], a_model), data->GetBoneDataSkinToBone(i));
				}
			}
			const auto            middles = PaperMesh::Split(triangles, count);
			const std::size_t     total = count + middles.size();
			std::vector<NiPoint3> places(total);
			auto* const           vertices = List<std::uint8_t>(a_side.skin, total * stride);
			auto* const           list = List<std::uint16_t>(a_side.skin, triangles.size());
			auto* const           order = List<std::uint16_t>(a_side.skin, total);
			auto* const           weights = List<float>(a_side.skin, total * 4);
			auto* const           palette = List<std::uint8_t>(a_side.skin, total * 4);
			auto* const           boneList = List<std::uint16_t>(a_side.skin, PaperMesh::kBones);
			if (!vertices || !list || !order || !weights || !palette || !boneList) {
				return "out of memory";
			}
			std::memcpy(vertices, buffer->rawVertexData, count * stride);
			std::ranges::copy(triangles, list);

			NiPoint3 least{ 1000.0f, 1000.0f, 1000.0f };
			NiPoint3 most{ -1000.0f, -1000.0f, -1000.0f };
			for (std::uint32_t v = 0; v < count; ++v) {
				const auto* at = vertices + v * stride;
				NiPoint3    rest;
				std::memcpy(&rest, at, sizeof(float) * 3);  // (full floats in every mesh of the game, whatever its flag says)
				NiPoint3 posed;
				float    sum = 0.0f;
				for (int k = 0; k < 4; ++k) {
					const float weight = Half(at + skinning + k * 2);
					const auto  bone = at[skinning + 8 + k];
					if (weight > 0.0f && bone < bones.size()) {
						posed += Moved(bones[bone], rest) * weight;
						sum += weight;
					}
				}
				if (!(sum > 0.5f)) {
					return "a vertex without bones";
				}
				const NiPoint3 place = posed / sum;
				places[v] = place;
				least = { std::min(least.x, place.x), std::min(least.y, place.y), std::min(least.z, place.z) };
				most = { std::max(most.x, place.x), std::max(most.y, place.y), std::max(most.z, place.z) };
			}
			if (!(most.x - least.x > 14.0f && most.x - least.x < 20.0f && most.y - least.y > 18.0f && most.y - least.y < 26.0f && most.z - least.z < 3.0f)) {
				return "not the game's sheet";
			}

			// between two vertices: everything halfway
			const auto halves = [](std::uint8_t* a_to, const std::uint8_t* a_a, const std::uint8_t* a_b) {
				for (int k = 0; k < 4; k += 2) {
					PutHalf(a_to + k, (Half(a_a + k) + Half(a_b + k)) * 0.5f);
				}
			};
			const auto bytes = [](std::uint8_t* a_to, const std::uint8_t* a_a, const std::uint8_t* a_b) {
				for (int k = 0; k < 4; ++k) {
					a_to[k] = static_cast<std::uint8_t>((a_a[k] + a_b[k] + 1) / 2);
				}
			};
			for (std::size_t m = 0; m < middles.size(); ++m) {
				const auto* const a = vertices + middles[m].first * stride;
				const auto* const b = vertices + middles[m].second * stride;
				auto* const       to = vertices + (count + m) * stride;
				std::memcpy(to, a, stride);
				float ends[2];  // (the bitangent's x rides behind the position)
				std::memcpy(&ends[0], a + 12, 4);
				std::memcpy(&ends[1], b + 12, 4);
				if (const float mean = (ends[0] + ends[1]) * 0.5f; std::isfinite(mean)) {
					std::memcpy(to + 12, &mean, 4);
				}
				for (const auto& [flag, attribute] : { std::pair{ Vertex::VF_UV, Vertex::VA_TEXCOORD0 }, std::pair{ Vertex::VF_UV_2, Vertex::VA_TEXCOORD1 } }) {
					if (desc.HasFlag(flag)) {
						const auto at = desc.GetAttributeOffset(attribute);
						halves(to + at, a + at, b + at);
					}
				}
				for (const auto& [flag, attribute] : { std::pair{ Vertex::VF_NORMAL, Vertex::VA_NORMAL }, std::pair{ Vertex::VF_TANGENT, Vertex::VA_BINORMAL },
						 std::pair{ Vertex::VF_COLORS, Vertex::VA_COLOR } }) {
					if (desc.HasFlag(flag)) {
						const auto at = desc.GetAttributeOffset(attribute);
						bytes(to + at, a + at, b + at);
					}
				}
				places[count + m] = (places[middles[m].first] + places[middles[m].second]) * 0.5f;
			}
			for (std::size_t v = 0; v < total; ++v) {
				auto* const at = vertices + v * stride;
				const auto  hung = PaperMesh::Weights(places[v]);
				std::memcpy(at, &places[v], sizeof(float) * 3);
				order[v] = static_cast<std::uint16_t>(v);
				for (int k = 0; k < 4; ++k) {
					PutHalf(at + skinning + k * 2, hung.weights[k]);
					at[skinning + 8 + k] = hung.bones[k];
					weights[v * 4 + k] = hung.weights[k];
					palette[v * 4 + k] = hung.bones[k];
				}
			}
			for (int i = 0; i < PaperMesh::kBones; ++i) {
				boneList[i] = static_cast<std::uint16_t>(i);
			}

			auto* const shape = static_cast<TriShape*>(RE::malloc(sizeof(TriShape)));
			if (!shape) {
				return "out of memory";
			}
			std::memset(static_cast<void*>(shape), 0, sizeof(TriShape));
			a_side.skin.shape = shape;
			shape->vertexDesc = desc;
			shape->refCount = 1;
			shape->rawVertexData = vertices;
			shape->rawIndexData = list;

			auto* const block = static_cast<std::size_t*>(RE::malloc(sizeof(std::size_t) + sizeof(Partition)));
			if (!block) {
				return "out of memory";
			}
			a_side.skin.block = block;
			*block = 1;
			auto* const part = reinterpret_cast<Partition*>(block + 1);
			std::memcpy(static_cast<void*>(part), &source, sizeof(Partition));
			part->bones = boneList;
			part->weights = weights;
			part->vertexMap = order;
			part->bonePalette = palette;
			part->triList = list;
			part->stripLengths = nullptr;
			part->strips = 0;
			part->vertices = static_cast<std::uint16_t>(total);
			part->triangles = static_cast<std::uint16_t>(triangles.size() / 3);
			part->numBones = static_cast<std::uint16_t>(PaperMesh::kBones);
			part->bonesPerVertex = 4;
			part->buffData = shape;

			auto* const ours = static_cast<RE::NiSkinPartition*>(RE::malloc(sizeof(RE::NiSkinPartition)));
			if (!ours) {
				return "out of memory";
			}
			std::memcpy(static_cast<void*>(ours), donorPart, sizeof(RE::NiSkinPartition));
			*reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::uint8_t*>(ours) + 8) = 0;  // NiRefObject's count
			std::memcpy(static_cast<void*>(&ours->partitions), &part, sizeof(void*));
			ours->numPartitions = 1;
			ours->vertexCount = static_cast<std::uint32_t>(total);
			a_side.skin.partition = RE::NiPointer<RE::NiSkinPartition>(ours);

			a_side.geometry.reset(a_geometry);
			a_side.donor.reset(a_donor);
			a_side.donorPart.reset(donorPart);
			a_side.places = std::move(places);
			a_side.stride = stride;
			return nullptr;
		}

		// its vertices and triangles go to the graphics card
		bool Upload(Side& a_side)
		{
			auto* const       shape = a_side.skin.shape;
			const std::size_t triangles = a_side.skin.partition->partitions[0].triangles;
			shape->vertexBuffer = MakeBuffer(shape->rawVertexData, a_side.places.size() * a_side.stride, W::D3D11_BIND_VERTEX_BUFFER);
			shape->indexBuffer = MakeBuffer(shape->rawIndexData, triangles * 3 * sizeof(std::uint16_t), W::D3D11_BIND_INDEX_BUFFER);
			return shape->vertexBuffer && shape->indexBuffer;
		}

		// value = slope * at + start, through all the points; false: they do not lie on a line (some letters are uneven by 0.035)
		bool Line(const std::vector<std::pair<float, float>>& a_points, float& a_slope, float& a_start)
		{
			double x = 0.0, y = 0.0, xx = 0.0, xy = 0.0;
			for (const auto& [at, value] : a_points) {
				x += at;
				y += value;
				xx += static_cast<double>(at) * at;
				xy += static_cast<double>(at) * value;
			}
			const double n = static_cast<double>(a_points.size());
			const double spread = n * xx - x * x;
			if (n < 3.0 || spread < 1e-3) {
				return false;
			}
			a_slope = static_cast<float>((n * xy - x * y) / spread);
			a_start = static_cast<float>((y - a_slope * x) / n);
			return std::ranges::all_of(a_points, [&](const auto& a_point) { return std::abs(a_slope * a_point.first + a_start - a_point.second) < 0.06f; });
		}

		// The back gets the front's place in the picture, seen from behind: the game's own has it mirrored (it is only paper
		// there). False: the front isn't laid out as a page.
		bool TextOnBack(const Side& a_front, Side& a_back)
		{
			const auto frontDesc = a_front.skin.shape->vertexDesc;
			const auto backDesc = a_back.skin.shape->vertexDesc;
			if (!frontDesc.HasFlag(Vertex::VF_UV) || !backDesc.HasFlag(Vertex::VF_UV)) {
				return false;
			}
			const auto                           at = frontDesc.GetAttributeOffset(Vertex::VA_TEXCOORD0);
			std::vector<std::pair<float, float>> across, upward;
			for (std::size_t v = 0; v < a_front.places.size(); ++v) {
				const auto* const uv = a_front.skin.shape->rawVertexData + v * a_front.stride + at;
				across.emplace_back(a_front.places[v].x, Half(uv));
				upward.emplace_back(a_front.places[v].y, Half(uv + 2));
			}
			float u, uStart, v, vStart;
			if (!Line(across, u, uStart) || !Line(upward, v, vStart) || std::abs(u) < 0.02f || std::abs(v) < 0.02f) {
				return false;
			}
			const auto [least, most] = std::ranges::minmax(across | std::views::keys);
			const float turned = least + most;  // x seen from behind
			const auto  to = backDesc.GetAttributeOffset(Vertex::VA_TEXCOORD0);
			const bool  tangents = backDesc.HasFlag(Vertex::VF_NORMAL) && backDesc.HasFlag(Vertex::VF_TANGENT);
			const auto  normal = backDesc.GetAttributeOffset(Vertex::VA_NORMAL);
			const auto  tangent = backDesc.GetAttributeOffset(Vertex::VA_BINORMAL);
			for (std::size_t i = 0; i < a_back.places.size(); ++i) {
				auto* const vertex = a_back.skin.shape->rawVertexData + i * a_back.stride;
				PutHalf(vertex + to, u * (turned - a_back.places[i].x) + uStart);
				PutHalf(vertex + to + 2, v * a_back.places[i].y + vStart);
				if (!tangents) {
					continue;
				}
				// (the relief's direction across the sheet turns round with it: whichever of the two vectors that is)
				const auto flip = [](std::uint8_t& a_byte) { a_byte = static_cast<std::uint8_t>(255 - a_byte); };
				if (std::abs(vertex[tangent] - 127.5f) > std::abs(vertex[tangent + 1] - 127.5f)) {
					flip(vertex[tangent]);
					flip(vertex[tangent + 1]);
					flip(vertex[tangent + 2]);
				} else {
					float x;
					std::memcpy(&x, vertex + 12, 4);
					x = -x;
					std::memcpy(vertex + 12, &x, 4);
					flip(vertex[normal + 3]);
					flip(vertex[tangent + 3]);
				}
			}
			return true;
		}

		// the donor's skin (our bones, made by the game) with our partition goes onto the letter's side
		void Take(Side& a_side)
		{
			auto&       runtime = a_side.geometry->GetGeometryRuntimeData();
			const auto& donor = a_side.donor->GetGeometryRuntimeData().skinInstance;
			const auto& part = a_side.skin.partition->partitions[0];
			a_side.own = runtime.skinInstance;
			donor->skinPartition = a_side.skin.partition;
			runtime.skinInstance = donor;
			if (const auto shape = a_side.geometry->AsTriShape()) {
				auto& counts = shape->GetTrishapeRuntimeData();
				a_side.triangles = counts.triangleCount;
				a_side.vertices = counts.vertexCount;
				if (counts.triangleCount) {
					counts.triangleCount = part.triangles;
				}
				if (counts.vertexCount) {
					counts.vertexCount = part.vertices;
				}
			}
		}

		void GiveBack(Side& a_side)
		{
			if (!a_side.geometry || !a_side.own) {
				return;
			}
			auto& runtime = a_side.geometry->GetGeometryRuntimeData();
			if (runtime.skinInstance.get() != a_side.donor->GetGeometryRuntimeData().skinInstance.get()) {
				return;
			}
			runtime.skinInstance = a_side.own;
			if (const auto shape = a_side.geometry->AsTriShape()) {
				auto& counts = shape->GetTrishapeRuntimeData();
				counts.triangleCount = a_side.triangles;
				counts.vertexCount = a_side.vertices;
			}
		}

		// our bones' model, a copy of its own for this letter
		bool LoadBones(State& state, std::array<RE::BSGeometry*, kSides>& a_donors)
		{
			RE::NiPointer<RE::NiNode> loaded;
			if (RE::BSModelDB::Demand(kModel, loaded, RE::BSModelDB::DBTraits::ArgsType{}) != RE::BSResource::ErrorCode::kNone || !loaded) {
				logs::warn("Paper: meshes\\{} not found (is the mod installed whole?): letters stay stiff", kModel);
				return false;
			}
			const auto copy = loaded->Clone();
			state.root.reset(copy ? netimmerse_cast<RE::NiAVObject*>(copy) : nullptr);
			const auto paper = state.root ? state.root->GetObjectByName("Paper") : nullptr;
			state.paper.reset(paper ? paper->AsNode() : nullptr);
			if (!state.paper) {
				logs::warn("Paper: meshes\\{} isn't what it should be: letters stay stiff", kModel);
				return false;
			}
			for (int i = 0; i < PaperMesh::kBones; ++i) {
				state.bones[i].reset(state.paper->GetObjectByName(std::format("Paper{:02}", i)));
			}
			for (int i = 0; i < kSides; ++i) {
				const auto side = state.root->GetObjectByName(std::format("PaperSide{}", i));
				a_donors[i] = side ? side->AsGeometry() : nullptr;
				const auto skin = a_donors[i] ? a_donors[i]->GetGeometryRuntimeData().skinInstance.get() : nullptr;
				bool       right = skin && skin->bones && skin->skinData && skin->skinData->GetBoneCount() == static_cast<std::uint32_t>(PaperMesh::kBones);
				for (int bone = 0; right && bone < PaperMesh::kBones; ++bone) {
					right = state.bones[bone] && skin->bones[bone] == state.bones[bone].get();
				}
				if (!right) {
					logs::warn("Paper: the copy of meshes\\{} hangs on other bones: letters stay stiff", kModel);
					return false;
				}
			}
			return true;
		}

		// our bones for this letter (else it stays stiff)
		void Make(State& state, RE::NiAVObject* a_model, const std::function<void()>& a_unfold)
		{
			state = {};
			state.model.reset(a_model);
			state.failed = true;
			std::array<RE::BSGeometry*, kSides> donors{};
			if (!LoadBones(state, donors)) {
				return;
			}
			a_unfold();
			for (std::size_t i = 0; i < state.fold.size(); ++i) {
				state.fold[i] = a_model->GetObjectByName(PaperMesh::kFoldBones[i]);
				if (!state.fold[i]) {
					logs::info("Paper: a letter with other bones, it stays stiff");
					return;
				}
				state.unfolded[i] = Undone(InModel(state.fold[i], a_model));
			}
			std::string names;
			const char* why = nullptr;
			RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* a_geometry) {
				if (!a_geometry->GetGeometryRuntimeData().skinInstance) {
					return RE::BSVisit::BSVisitControl::kContinue;  // (the page's text shape: never shown)
				}
				if (state.sides.size() >= static_cast<std::size_t>(kSides)) {
					why = "more than two sides";
					return RE::BSVisit::BSVisitControl::kStop;
				}
				auto& side = state.sides.emplace_back();
				why = Hang(side, a_geometry, donors[state.sides.size() - 1], a_model);
				if (why) {
					return RE::BSVisit::BSVisitControl::kStop;
				}
				const auto& part = side.skin.partition->partitions[0];
				names += std::format("{}{} ({} vertices, {} triangles)", names.empty() ? "" : ", ", a_geometry->name.c_str(), part.vertices, part.triangles);
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			if (why || state.sides.empty()) {
				logs::info("Paper: this letter stays stiff: {}", why ? why : "no page found");
				return;
			}
			bool pages = false;
			if (state.sides.size() == 2) {
				const bool second = std::string_view(state.sides[1].geometry->name.c_str()) == kFront;
				if (second || std::string_view(state.sides[0].geometry->name.c_str()) == kFront) {
					pages = TextOnBack(state.sides[second ? 1 : 0], state.sides[second ? 0 : 1]);
				}
			}
			for (auto& side : state.sides) {
				if (!Upload(side)) {
					logs::warn("Paper: this letter stays stiff: no buffers from the graphics card");
					return;
				}
			}
			for (auto& side : state.sides) {
				Take(side);
			}
			both = pages || both;
			if (state.paper->parent) {
				state.paper->parent->DetachChild(state.paper.get());
			}
			state.failed = false;
			logs::debug("Paper: the letter bends: {}; {}", names, pages ? "text on both sides" : "text only on its front");
		}

		// The air: the hand is never quite still, so the free edges always stir a little (against the sheet: a_out is where
		// its face looks); outside the wind takes hold of it too.
		NiPoint3 Breeze(const NiPoint3& a_out)
		{
			const float t = clock;
			const auto  stir = [t](float a_pace, float a_start) {
				return 0.55f * std::sin(1.15f * a_pace * t + a_start) + 0.45f * std::sin(2.35f * a_pace * t + 1.7f * std::sin(0.43f * t + a_start));
			};
			NiPoint3   air = a_out * (kDraft * stir(1.0f, 0.0f));
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto cell = player ? player->GetParentCell() : nullptr;
			const auto sky = RE::Sky::GetSingleton();
			if (!sky || !cell || cell->IsInteriorCell() || !std::isfinite(sky->windSpeed) || !std::isfinite(sky->windAngle)) {
				return air;
			}
			const float speed = sky->windSpeed;
			const float now = kBreezeMost * (0.15f + 0.85f * Clamp01(speed > 1.0f ? speed / 255.0f : speed));
			const float gust = 0.5f + 0.5f * std::sin(0.57f * t + 1.0f) * std::sin(0.31f * t);
			// (it pushes from one side and flutters along the sheet, wherever the reader faces)
			air += NiPoint3{ std::sin(sky->windAngle), std::cos(sky->windAngle), 0.0f } * (now * 0.5f * gust);
			air += a_out * (now * 0.6f * gust * stir(2.4f, 2.0f));
			return air;
		}

		State* Find(const RE::NiAVObject* a_model)
		{
			const auto found = std::ranges::find_if(states, [&](const State& a_state) { return a_model && a_state.model.get() == a_model; });
			return found != states.end() ? &*found : nullptr;
		}

		// our bones as the paper is bent now
		void Hang(State& state, const State* a_under)
		{
			const auto&                held = state.held;
			std::array<NiTransform, 4> folds;
			for (std::size_t i = 0; i < folds.size(); ++i) {
				folds[i] = Combine(InModel(state.fold[i], held.model), state.unfolded[i]);
			}
			const float scale = held.world.scale / std::max(held.inItem.scale, 0.01f);
			for (int i = 0; i < PaperMesh::kBones; ++i) {
				NiTransform rest;
				rest.translate = PaperMesh::Rest(i);
				NiTransform bone = Combine(folds[PaperMesh::kRowFold[i / PaperMesh::kColumns]], rest);
				if (state.weight > 0.0f) {
					const NiPoint3 at = Moved(held.inItemFlat, rest.translate);
					auto           bend = state.sheet.At(at.x, at.y);
					if (a_under && held.withIt > 0.0f && held.withIt < 1.0f) {
						const NiPoint3 there = Moved(held.place, at);
						const auto     its = a_under->sheet.At(there.x, there.y);
						bend.move = Lerp(bend.move, its.move, held.withIt);
						bend.turn = Slerp(bend.turn, its.turn, held.withIt);
					}
					NiTransform world = Combine(held.world, bone);
					world.translate += bend.move * (state.weight * scale);
					world.rotate = Slerp(NiMatrix3{}, bend.turn, state.weight) * world.rotate;
					bone = ToLocal(held.world, world);
				}
				state.bones[i]->local = bone;
			}
			state.paper->local = ToLocal(state.paper->parent->world, held.world);
			RE::NiUpdateData update{};
			state.paper->Update(update);
		}
	}

	bool BothSides() { return both; }

	void Pose(const Held& a_held, RE::NiNode* a_parent, float a_delta, const std::function<void()>& a_unfold)
	{
		if (!a_held.model || !a_parent) {
			return;
		}
		auto* known = Find(a_held.model);
		if (!known) {
			if (states[0].model && (!a_held.on || states[1].model)) {
				Drop();
			}
			known = states[0].model ? &states[1] : &states[0];
			auto& state = *known;
			// (its own bones keep the fold they have right now)
			std::array<std::pair<RE::NiAVObject*, NiTransform>, 4> folded{};
			for (std::size_t i = 0; i < folded.size(); ++i) {
				if (const auto bone = a_held.model->GetObjectByName(PaperMesh::kFoldBones[i])) {
					folded[i] = { bone, bone->local };
				}
			}
			Make(state, a_held.model, a_unfold);
			for (const auto& [bone, local] : folded) {
				if (bone) {
					bone->local = local;
				}
			}
		}
		auto& state = *known;
		if (state.failed) {
			return;
		}
		if (state.paper->parent != a_parent) {
			if (state.paper->parent) {
				state.paper->parent->DetachChild(state.paper.get());
			}
			a_parent->AttachChild(state.paper.get(), true);
		}
		auto* const under = Find(a_held.on);
		if (!under) {
			clock += a_delta;
		}

		const NiTransform sheet = Combine(a_held.world, Undone(a_held.inItem));
		state.held = a_held;
		state.weight = a_held.strength > 0.0f ? Smooth((a_held.unfolded - kLoose) / (1.0f - kLoose)) * a_held.bent : 0.0f;
		if (under && a_held.withIt >= 1.0f) {
			state.sheet.LieOn(under->sheet, sheet, a_held.place);
		} else if (state.weight <= 0.0f) {
			state.sheet.Carry(sheet, a_held.halfWidth, a_held.halfHeight, { .wide = a_held.wide }, a_held.strength, a_delta);
		} else {
			state.sheet.Step(sheet, a_held.halfWidth, a_held.halfHeight, { a_held.leftHolds, a_held.rightHolds, a_held.freeHolds, a_held.freeAt, a_held.wide }, Breeze(Column(sheet.rotate, 2)), a_held.strength, a_delta);
			if (under && !under->failed && under->weight > 0.0f && a_held.side != 0.0f) {
				state.sheet.KeepOff(under->sheet, sheet.scale, a_held.side, a_held.apart);
				Hang(*under, nullptr);  // (the other one gave way too)
			}
		}
		Hang(state, under);
	}

	void Drop()
	{
		both = false;
		for (auto& state : states) {
			if (!state.model) {
				continue;
			}
			for (auto& side : state.sides) {
				GiveBack(side);
			}
			if (state.paper && state.paper->parent) {
				state.paper->parent->DetachChild(state.paper.get());
			}
			garbage.push_back({ std::move(state) });
			state = {};
		}
	}

	void Tick()
	{
		for (auto& old : garbage) {
			if (--old.frames <= 0) {
				Free(old.old);
			}
		}
		std::erase_if(garbage, [](const Garbage& a_old) { return a_old.frames <= 0; });
	}
}
