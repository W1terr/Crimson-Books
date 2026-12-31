#include "Tome.h"

#include "Dissolve.h"
#include "MathUtil.h"
#include "Mesh.h"
#include "Pages.h"

#include <numeric>
#include <random>

namespace Tome
{
	using namespace MathUtil;

	namespace
	{
		using Color = RE::NiColor;

		struct School
		{
			const char* name;
			const char* model;
			Color       light;  // the light on the reader, most of the specks
			Color       deep;   // the darker ones
			Color       hot;    // the brightest, what comes right out of the gutter
			const char* sound;
		};
		const School kSchools[]{
			{ "no school", "Destruction", { 0.62f, 0.8f, 1.0f }, { 0.3f, 0.45f, 0.9f }, { 0.92f, 0.96f, 1.0f }, "MAGAlterationLightDrawSheatheLPMSD" },
			{ "Alteration", "Alteration", { 0.2f, 1.0f, 0.42f }, { 0.03f, 0.55f, 0.22f }, { 0.72f, 1.0f, 0.76f }, "MAGAlterationDrawSheatheLPMSD" },
			{ "Conjuration", "Conjuration", { 0.55f, 0.2f, 1.0f }, { 0.28f, 0.04f, 0.8f }, { 0.82f, 0.66f, 1.0f }, "MAGConjureDrawSheatheLPMSD" },
			{ "Destruction", "Destruction", { 1.0f, 0.09f, 0.03f }, { 0.75f, 0.01f, 0.0f }, { 1.0f, 0.4f, 0.24f }, "MAGFireboltDrawSheatheLPMSD" },
			{ "Illusion", "Illusion", { 0.12f, 0.55f, 1.0f }, { 0.02f, 0.2f, 0.85f }, { 0.62f, 0.86f, 1.0f }, "MAGIllusionDrawSheatheLPMSD" },
			{ "Restoration", "Restoration", { 1.0f, 0.74f, 0.22f }, { 0.95f, 0.42f, 0.04f }, { 1.0f, 0.93f, 0.66f }, "MAGRestorationDrawSheatheLPMSD" },
		};

		constexpr const char* kModel = "CrimsonBooks\\Tome.nif";

		// the open book (its model's space: x to the right, y up the page, z to the reader)
		constexpr float kSpine = -9.28f;
		constexpr float kPageWide = 18.23f;
		constexpr float kPageHigh = 23.0f;

		constexpr float kGlowFollow = 5.0f;     // the light comes and goes (a second)
		// (What shines too much is not brighter: the game's and other mods' last pass over the picture washes it out, or turns it
		// dark. All of this together stays below 3 where it is brightest, and the paper can still be seen.)
		constexpr float kPagesShine = 0.12f;    // how much the paper glows by itself
		constexpr float kCoverShines = 0.9f;    // ... the whole book, once it falls apart
		constexpr float kLightRadius = 230.0f;  // units
		constexpr float kLightPower = 1.2f;
		constexpr float kNearest = 15.0f;      // the game draws nothing nearer to the camera
		constexpr float kEyeRoom = 17.0f;      // the rays end before it
		constexpr float kEyeFade = 8.0f;       // the specks get small over this
		constexpr float kLightAhead = 9.0f;    // before the pages
		constexpr float kFan = 1.0f;            // the shafts lean this far to both sides (radians)
		constexpr float kSheetsEnd = 0.6f;      // the light on the pages is out when so much of the book is gone
		constexpr float kSoundVolume = 0.45f;
		constexpr float kLetGoTime = 0.7f;      // let go while it falls apart: the rest is gone so soon

		// the specks: how bright each shape of them is, and which color it has (0 the deep one, 1 the light's, 2 the hot one)
		constexpr std::pair<float, float> kDustLook[]{ { 1.5f, 1.0f }, { 2.2f, 1.35f }, { 1.3f, 0.4f }, { 2.0f, 1.0f }, { 2.6f, 1.8f }, { 1.4f, 0.7f }, { 1.8f, 1.2f }, { 1.5f, 0.9f },
			{ 2.4f, 1.1f }, { 1.2f, 0.6f }, { 2.0f, 1.5f }, { 1.6f, 1.0f }, { 1.7f, 1.4f } };
		static_assert(std::size(kDustLook) == kDustShapes);
		constexpr std::size_t kDust = static_cast<std::size_t>(kDustShapes) * kDustEach;
		constexpr std::size_t kMotes = kDustEach;  // (the last shape's: they rise from the pages before)
		constexpr std::size_t kSpots = kDust - kMotes;
		constexpr float       kMotesEvery = 0.045f;  // seconds

		struct Speck
		{
			NiPoint3 at;
			NiPoint3 speed;
			float    age{ 0.0f };
			float    life{ 0.0f };  // 0: none
			float    size{ 0.0f };
			float    turn{ 0.0f };
			float    spin{ 0.0f };
			float    seed{ 0.0f };
		};

		// a place on the book, and when it goes
		struct Spot
		{
			NiPoint3 at;  // in the model's space
			NiPoint3 out;
			float    when{ 1.0f };
		};

		struct Part
		{
			RE::NiPointer<RE::BSGeometry> geometry;
			RE::BSLightingShaderProperty* property{ nullptr };
			RE::NiAlphaProperty*          alpha{ nullptr };
			std::string                   picture;
			int                           cutout{ 0 };  // the alpha its own holes start at
			float                         until{ 0.5f };  // its picture can't be had: gone all at once
			bool                          page{ false };
			bool                          swapped{ false };
			Color*                        shine{ nullptr };
			Color                         shone;  // its own glow
			float                         shoneMuch{ 1.0f };
		};

		struct EffectShape
		{
			RE::NiAVObject*             shape{ nullptr };
			RE::BSEffectShaderMaterial* material{ nullptr };
			std::vector<RE::NiAVObject*> bones;
		};

		struct Ray
		{
			float y{ 0.0f };      // where it comes out of the gutter: -0.5..0.5 of its length
			float leanX{ 0.0f };  // to the side, up the page (radians)
			float leanY{ 0.0f };
			float length{ 1.0f };
			float width{ 1.0f };
			float pace{ 1.0f };
			float seed{ 0.0f };
		};

		// a line across an open page, from its lower to its upper edge (world)
		struct Line
		{
			NiPoint3 at;     // its middle
			NiPoint3 along;  // up the page, as long as the line
		};
		constexpr std::size_t kLines = std::size(kColumns);
		constexpr int         kFlowShapes = 2;

		struct Show
		{
			bool                          on{ false };
			bool                          let{ false };
			int                           school{ 0 };
			RE::NiPointer<RE::NiAVObject> model;
			std::vector<Part>             parts;
			RE::NiPointer<RE::NiNode>     effects;
			std::array<EffectShape, kDustShapes> dust;
			std::array<EffectShape, kRayShapes>  rays;
			EffectShape                          halos;
			std::array<EffectShape, kVeilShapes> veils;
			// on the two pages
			std::array<EffectShape, kFlowShapes> flows;
			EffectShape                          runes;
			EffectShape                          seam;
			std::array<Ray, static_cast<std::size_t>(kRayShapes) * kRaysEach> ways;
			std::array<Speck, kDust>      specks;
			std::vector<Spot>             spots;
			std::size_t                   nextSpot{ 0 };
			std::size_t                   nextMote{ 0 };
			float                         moteIn{ 0.0f };
			RE::NiPointer<RE::NiPointLight> light;
			bool                          lit{ false };
			RE::BSSoundHandle             sound;
			bool                          sounding{ false };
			float                         glowTo{ 0.0f };
			float                         glow{ 0.0f };
			float                         gone{ 0.0f };
			float                         flash{ 0.0f };
			float                         flashed{ -1.0f };  // seconds since it began
			float                         time{ 0.0f };
			// the pages as they are now (world): left, right
			std::array<NiTransform, 2>    pages;
			std::array<std::array<Line, kLines>, 2> lines;
			NiPoint3                      middle;
			NiPoint3                      out;  // away from the pages
			bool                          seen{ false };  // (the book has been placed)
		};
		Show                       show;
		auto&                      original = *new RE::NiPointer<RE::NiNode>;  // (never freed: the game is gone before us)
		std::minstd_rand           dice{ 20261230 };

		float Random(float a_from, float a_to) { return std::uniform_real_distribution<float>(a_from, a_to)(dice); }

		NiPoint3 Apply(const NiTransform& a_by, const NiPoint3& a_point) { return a_by.translate + a_by.rotate * (a_point * a_by.scale); }

		Color Mix(const Color& a_from, const Color& a_to, float a_t)
		{
			return { std::lerp(a_from.red, a_to.red, a_t), std::lerp(a_from.green, a_to.green, a_t), std::lerp(a_from.blue, a_to.blue, a_t) };
		}

		const School& Look() { return kSchools[show.school]; }

		// 0 the deep color, 1 the light's, 2 the hot one
		Color Shade(float a_which) { return a_which < 1.0f ? Mix(Look().deep, Look().light, a_which) : Mix(Look().light, Look().hot, a_which - 1.0f); }

		// ---- the book's own shapes

		// One for each shape, kept for good. (Made like the game makes it: zeroed, with its table. The game's own copies of a model
		// share the one of the original, so those must not be changed.)
		RE::NiAlphaProperty* AlphaOf(std::size_t a_index)
		{
			static auto& made = *new std::array<RE::NiPointer<RE::NiAlphaProperty>, 24>;
			auto&        one = made[std::min(a_index, made.size() - 1)];
			if (!one) {
				const auto memory = RE::malloc(sizeof(RE::NiAlphaProperty));
				std::memset(memory, 0, sizeof(RE::NiAlphaProperty));
				*static_cast<std::uintptr_t*>(memory) = RE::VTABLE_NiAlphaProperty[0].address();
				one.reset(static_cast<RE::NiAlphaProperty*>(memory));
			}
			return one.get();
		}

		std::string_view NameOf(const RE::NiAVObject* a_object)
		{
			const auto name = a_object->name.c_str();
			return name ? name : "";
		}

		std::string PictureOf(const RE::BSLightingShaderProperty* a_property)
		{
			const auto material = static_cast<const RE::BSLightingShaderMaterialBase*>(a_property->material);
			if (material->diffuseTexture && !material->diffuseTexture->name.empty()) {
				return material->diffuseTexture->name.c_str();
			}
			const auto path = material->textureSet ? material->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse) : nullptr;
			return path ? path : "";
		}

		void TakeParts()
		{
			constexpr std::uint16_t kBlend = 1;
			constexpr std::uint16_t kTest = 0x200;
			RE::BSVisit::TraverseScenegraphGeometries(show.model.get(), [&](RE::BSGeometry* a_geometry) {
				auto&      data = a_geometry->GetGeometryRuntimeData();
				const auto property = data.shaderProperty ? netimmerse_cast<RE::BSLightingShaderProperty*>(data.shaderProperty.get()) : nullptr;
				if (!property || !property->material || property->material->GetType() != RE::BSShaderMaterial::Type::kLighting || a_geometry->GetAppCulled()) {
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				Part part;
				part.geometry.reset(a_geometry);
				part.property = property;
				part.page = NameOf(a_geometry).starts_with("Base Page");
				part.until = Random(0.3f, 0.7f);
				const auto own = data.alphaProperty.get();
				if (!own || (own->alphaFlags & kBlend) == 0) {
					part.picture = PictureOf(property);
					part.cutout = own && own->alphaFlags & kTest ? own->alphaThreshold : 0;
					part.alpha = AlphaOf(show.parts.size());
					part.alpha->alphaFlags = 0x12EC;  // no blending; tested: more than the threshold
					part.alpha->alphaThreshold = static_cast<std::uint8_t>(part.cutout);
					data.alphaProperty.reset(part.alpha);
				}
				// a material and a glow of its own
				property->SetMaterial(property->material, true);
				if (property->emissiveColor) {
					part.shone = *property->emissiveColor;
				}
				part.shoneMuch = property->emissiveMult;
				if (!property->flags.all(RE::BSShaderProperty::EShaderPropertyFlag::kOwnEmit)) {
					part.shone = {};
				}
				// (the old one may be the original model's too; what the game does with this one is right for either)
				part.shine = static_cast<Color*>(RE::malloc(sizeof(Color)));
				*part.shine = part.shone;
				property->emissiveColor = part.shine;
				property->SetFlags(RE::BSShaderProperty::EShaderPropertyFlag8::kOwnEmit, true);
				show.parts.push_back(std::move(part));
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}

		// a skinned shape as it is now, in the world
		struct Posed
		{
			std::vector<NiPoint3>             at;
			std::vector<std::array<float, 2>> uv;
			std::vector<std::uint16_t>        corners;  // three each
		};

		bool Pose(const RE::BSGeometry* a_geometry, Posed& a_out)
		{
			using VF = RE::BSGraphics::Vertex;
			a_out = {};
			const auto skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
			const auto partition = skin ? skin->skinPartition.get() : nullptr;
			if (!partition || !skin->skinData || !skin->bones || partition->numPartitions == 0 || partition->partitions.size() != partition->numPartitions) {
				return false;
			}
			const auto buffer = partition->partitions[0].buffData;
			if (!buffer || !buffer->rawVertexData) {
				return false;
			}
			auto       desc = buffer->vertexDesc;
			const auto stride = Mesh::Stride(desc);
			if (stride == 0 || !desc.HasFlag(VF::VF_SKINNED) || !desc.HasFlag(VF::VF_VERTEX) || !desc.HasFlag(VF::VF_UV)) {
				return false;
			}
			const auto               skinning = desc.GetAttributeOffset(VF::VA_SKINNING);
			const auto               texture = desc.GetAttributeOffset(VF::VA_TEXCOORD0);
			const auto               count = skin->skinData->GetBoneCount();
			std::vector<NiTransform> bones(count);
			for (std::uint32_t i = 0; i < count; ++i) {
				if (skin->bones[i]) {
					bones[i] = Combine(skin->bones[i]->world, skin->skinData->GetBoneDataSkinToBone(i));
				}
			}
			a_out.at.resize(partition->vertexCount);
			a_out.uv.resize(partition->vertexCount);
			for (std::uint32_t v = 0; v < partition->vertexCount; ++v) {
				const auto* at = buffer->rawVertexData + static_cast<std::size_t>(v) * stride;
				NiPoint3    p;
				std::memcpy(&p, at, sizeof(float) * 3);  // (full floats in every skinned mesh of the game, whatever its flag says)
				NiPoint3 sum;
				float    all = 0.0f;
				for (int k = 0; k < 4; ++k) {
					const float weight = Mesh::Half(at + skinning + k * 2);
					const auto  bone = at[skinning + 8 + k];
					if (weight > 0.0f && bone < count) {
						sum += Apply(bones[bone], p) * weight;
						all += weight;
					}
				}
				a_out.at[v] = all > 0.5f ? sum / all : Apply(a_geometry->world, p);
				a_out.uv[v] = { Mesh::Half(at + texture), Mesh::Half(at + texture + 2) };
			}
			for (std::uint32_t i = 0; i < partition->numPartitions; ++i) {
				const auto& piece = partition->partitions[i];
				const auto* list = piece.buffData && piece.buffData->rawIndexData ? piece.buffData->rawIndexData : piece.triList;
				for (std::size_t k = 0; list && k < static_cast<std::size_t>(piece.triangles) * 3; ++k) {
					if (list[k] >= a_out.at.size()) {
						return false;
					}
					a_out.corners.push_back(list[k]);
				}
			}
			return a_out.corners.size() >= 3;
		}

		// The lines across a page as it is bent now. Every tome has its own cuts in the paper: they are found by the texture, whose
		// U runs across the page and V down it.
		bool FindLines(const Posed& a_page, const NiPoint3& a_spine, const NiPoint3& a_up, std::array<Line, kLines>& a_out)
		{
			struct Edge
			{
				float    u;
				float    v;
				NiPoint3 at;
			};
			static std::vector<Edge> top, bottom;
			top.clear();
			bottom.clear();
			std::array<float, 2> least{ FLT_MAX, FLT_MAX };
			std::array<float, 2> most{ -FLT_MAX, -FLT_MAX };
			for (const auto& uv : a_page.uv) {
				for (std::size_t i = 0; i < 2; ++i) {
					least[i] = std::min(least[i], uv[i]);
					most[i] = std::max(most[i], uv[i]);
				}
			}
			const float high = most[1] - least[1];
			if (most[0] - least[0] < 0.05f || high < 0.05f) {
				return false;
			}
			for (std::size_t i = 0; i < a_page.uv.size(); ++i) {
				const auto& [u, v] = a_page.uv[i];
				if (const float down = (v - least[1]) / high; down < 0.12f) {
					top.push_back({ u, v, a_page.at[i] });
				} else if (down > 0.85f) {
					bottom.push_back({ u, v, a_page.at[i] });
				}
			}
			if (top.size() < 2 || bottom.size() < 2) {
				return false;
			}
			std::ranges::sort(top, {}, &Edge::u);
			std::ranges::sort(bottom, {}, &Edge::u);
			const auto on = [](const std::vector<Edge>& a_edge, float a_u) {
				const auto next = std::ranges::lower_bound(a_edge, a_u, {}, &Edge::u);
				if (next == a_edge.begin() || next == a_edge.end()) {
					return next == a_edge.end() ? a_edge.back() : a_edge.front();
				}
				const auto& before = *std::prev(next);
				const float t = next->u - before.u > 1e-5f ? (a_u - before.u) / (next->u - before.u) : 0.0f;
				return Edge{ a_u, std::lerp(before.v, next->v, t), Lerp(before.at, next->at, t) };
			};
			const auto line = [&](float a_u) {
				const auto     upper = on(top, a_u);
				const auto     lower = on(bottom, a_u);
				const NiPoint3 down = (lower.at - upper.at) / std::max(lower.v - upper.v, 0.05f);  // (its edges are torn)
				const NiPoint3 first = upper.at + down * (least[1] - upper.v);
				const NiPoint3 last = lower.at + down * (most[1] - lower.v);
				const NiPoint3 along = first - last;
				return Line{ Lerp(first, last, 0.5f), along.Dot(a_up) < 0.0f ? along * -1.0f : along };
			};
			const bool turned = line(most[0]).at.GetDistance(a_spine) < line(least[0]).at.GetDistance(a_spine);
			for (std::size_t i = 0; i < kLines; ++i) {
				a_out[i] = line(std::lerp(turned ? most[0] : least[0], turned ? least[0] : most[0], kColumns[i]));
			}
			return true;
		}

		// where the left and the right page are and which way they face
		void FindPages()
		{
			const auto& model = show.model->world;
			show.out = Column(model.rotate, 2);
			show.middle = Apply(model, { kSpine, 0.0f, 0.0f });
			for (int side = 0; side < 2; ++side) {
				auto& page = show.pages[static_cast<std::size_t>(side)];
				page = model;
				page.translate = Apply(model, { kSpine + (side ? 0.5f : -0.5f) * kPageWide, 0.0f, 0.5f });
				const auto part = std::ranges::find_if(show.parts, [&](const Part& a_part) { return NameOf(a_part.geometry.get()) == (side ? "Base Page4" : "Base Page1"); });
				auto&        lines = show.lines[static_cast<std::size_t>(side)];
				static Posed posed;
				const bool   known = part != show.parts.end() && Pose(part->geometry.get(), posed);
				if (!known || !FindLines(posed, show.middle, Column(model.rotate, 1), lines)) {
					// (a flat page then)
					for (std::size_t i = 0; i < kLines; ++i) {
						lines[i] = { Apply(page, { (kColumns[i] - 0.5f) * (side ? kPageWide : -kPageWide), 0.0f, 0.0f }), Column(page.rotate, 1) * (kPageHigh * page.scale) };
					}
				}
				if (!known) {
					continue;
				}
				NiPoint3 middle;
				NiPoint3 facing;
				float    area = 0.0f;
				for (std::size_t i = 0; i + 2 < posed.corners.size(); i += 3) {
					const auto &a = posed.at[posed.corners[i]], &b = posed.at[posed.corners[i + 1]], &c = posed.at[posed.corners[i + 2]];
					const auto  normal = (b - a).Cross(c - a);
					const float size = normal.Length();
					middle += (a + b + c) * (size / 3.0f);
					facing += normal;
					area += size;
				}
				if (area > 1.0f && facing.Length() > 0.3f * area) {
					const auto z = Normalized(facing);
					const auto y = Normalized(Column(model.rotate, 1) - z * z.Dot(Column(model.rotate, 1)));
					page.translate = middle / area;
					page.rotate = FromColumns(y.Cross(z), y, z);
				}
			}
			show.middle = Lerp(show.pages[0].translate, show.pages[1].translate, 0.5f);
			show.out = Normalized(Column(show.pages[0].rotate, 2) + Column(show.pages[1].rotate, 2), show.out);
			// (the gutter is a dark gap between two pages of different height: both sheets of light meet over it)
			auto& left = show.lines[0][0];
			auto& right = show.lines[1][0];
			left = right = { Lerp(left.at, right.at, 0.5f) + show.out * (0.5f * show.pages[0].scale), Lerp(left.along, right.along, 0.5f) };
			show.seen = true;
		}

		// where the specks come from: anywhere on the book, each when its point goes
		void FindSpots()
		{
			show.spots.clear();
			struct Triangle
			{
				std::array<NiPoint3, 3>             at;
				std::array<std::array<float, 2>, 3> uv;
				NiPoint3                            out;
				float                               until{ -1.0f };
			};
			std::vector<Triangle> triangles;
			std::vector<float>    sizes;
			Posed                 posed;
			for (const auto& part : show.parts) {
				if (!Pose(part.geometry.get(), posed)) {
					continue;
				}
				for (std::size_t i = 0; i + 2 < posed.corners.size(); i += 3) {
					Triangle one;
					for (std::size_t k = 0; k < 3; ++k) {
						one.at[k] = posed.at[posed.corners[i + k]];
						one.uv[k] = posed.uv[posed.corners[i + k]];
					}
					const auto normal = (one.at[1] - one.at[0]).Cross(one.at[2] - one.at[0]);
					one.out = Normalized(normal);
					one.until = part.swapped ? -1.0f : part.until;
					triangles.push_back(one);
					sizes.push_back(normal.Length());
				}
			}
			const auto& model = show.model->world;
			const auto  place = [&](const NiPoint3& a_world, const NiPoint3& a_out, float a_when) {
                const auto back = model.rotate.Transpose();
                show.spots.push_back({ back * (a_world - model.translate) / std::max(model.scale, 0.01f), back * a_out, a_when });
			};
			if (std::accumulate(sizes.begin(), sizes.end(), 0.0f) > 1.0f) {
				std::discrete_distribution<std::size_t> pick(sizes.begin(), sizes.end());
				for (std::size_t i = 0; i < kSpots; ++i) {
					const auto& one = triangles[pick(dice)];
					float       a = Random(0.0f, 1.0f);
					float       b = Random(0.0f, 1.0f);
					if (a + b > 1.0f) {
						a = 1.0f - a;
						b = 1.0f - b;
					}
					const float c = 1.0f - a - b;
					const float when = one.until >= 0.0f ? one.until + Random(-0.04f, 0.1f) :
					                                       static_cast<float>(Dissolve::At(one.uv[0][0] * c + one.uv[1][0] * a + one.uv[2][0] * b, one.uv[0][1] * c + one.uv[1][1] * a + one.uv[2][1] * b)) / 255.0f;
					place(one.at[0] * c + one.at[1] * a + one.at[2] * b, one.out, when);
				}
			} else {
				logs::warn("The tome's shape can't be read: its specks come from where the pages are");
				for (std::size_t i = 0; i < kSpots; ++i) {
					const auto& page = show.pages[i % 2];
					place(Apply(page, { Random(-0.5f, 0.5f) * kPageWide, Random(-0.5f, 0.5f) * kPageHigh, 0.0f }), Column(page.rotate, 2), Random(0.0f, 1.0f));
				}
			}
			std::ranges::sort(show.spots, {}, &Spot::when);
			show.nextSpot = 0;
		}

		// ---- the light's own shapes

		RE::BSEffectShaderProperty* EffectOf(RE::NiAVObject* a_object)
		{
			const auto geometry = a_object ? a_object->AsGeometry() : nullptr;
			const auto property = geometry ? geometry->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
			return property ? netimmerse_cast<RE::BSEffectShaderProperty*>(property) : nullptr;
		}

		bool TakeEffect(EffectShape& a_out, const std::string& a_name, int a_bones)
		{
			const RE::BSFixedString name(a_name);
			a_out = {};
			a_out.shape = show.effects->GetObjectByName(name);
			const auto mine = EffectOf(a_out.shape);
			const auto theirs = EffectOf(original->GetObjectByName(name));
			// (drawn shapes must never share a shader property: the renderer keeps its passes in it and loops)
			if (!mine || !mine->material || !theirs || mine == theirs) {
				return false;
			}
			// (the renderer reads how much is shown from it, without asking whether there is one; a copy's is still the original's)
			mine->fadeNode = show.effects->AsFadeNode();
			if (!mine->fadeNode) {
				return false;
			}
			mine->SetMaterial(theirs->material, true);
			a_out.material = static_cast<RE::BSEffectShaderMaterial*>(mine->material);
			for (int i = 0; i < a_bones; ++i) {
				const auto bone = show.effects->GetObjectByName(RE::BSFixedString(std::format("{}_{:02}", a_name, i)));
				if (!bone) {
					return false;
				}
				a_out.bones.push_back(bone);
			}
			return a_out.material != theirs->material;
		}

		bool TakeEffects()
		{
			if (!original) {
				if (RE::BSModelDB::Demand(kModel, original, RE::BSModelDB::DBTraits::ArgsType{}) != RE::BSResource::ErrorCode::kNone || !original) {
					original.reset();
					return false;
				}
			}
			const auto copy = original->Clone();
			show.effects.reset(copy ? netimmerse_cast<RE::NiNode*>(copy) : nullptr);
			if (!show.effects) {
				return false;
			}
			bool good = true;
			for (int s = 0; s < kDustShapes; ++s) {
				good = good && TakeEffect(show.dust[static_cast<std::size_t>(s)], std::format("Dust{}", s), kDustEach);
			}
			for (int s = 0; s < kRayShapes; ++s) {
				good = good && TakeEffect(show.rays[static_cast<std::size_t>(s)], std::format("Rays{}", s), kRaysEach);
			}
			for (int s = 0; s < kVeilShapes; ++s) {
				good = good && TakeEffect(show.veils[static_cast<std::size_t>(s)], std::format("Veil{}", s), kVeilsEach);
			}
			constexpr int lines = 2 * static_cast<int>(kLines);
			for (int s = 0; s < kFlowShapes; ++s) {
				good = good && TakeEffect(show.flows[static_cast<std::size_t>(s)], std::format("Flow{}", s), lines);
			}
			return good && TakeEffect(show.halos, "Glow", kHalos) && TakeEffect(show.runes, "Runes", lines) && TakeEffect(show.seam, "Seam", lines);
		}

		void Paint(EffectShape& a_shape, const Color& a_color, float a_much)
		{
			const bool any = a_much > 0.004f;
			a_shape.shape->SetAppCulled(!any);
			if (any) {
				a_shape.material->baseColor = { a_color.red, a_color.green, a_color.blue, 1.0f };
				a_shape.material->baseColorScale = a_much;
			}
		}

		// a quad: its middle (a ray's foot), its sides with their lengths
		void Place(RE::NiAVObject* a_bone, const NiPoint3& a_at, const NiPoint3& a_x, const NiPoint3& a_y)
		{
			a_bone->local.translate = a_at;
			a_bone->local.rotate = FromColumns(a_x, a_y, Normalized(a_x.Cross(a_y)));
			a_bone->local.scale = 1.0f;
		}

		// the texture runs over the shape
		void Slide(EffectShape& a_shape, float a_u, float a_v)
		{
			const RE::NiPoint2 to{ a_u - std::floor(a_u), a_v - std::floor(a_v) };
			for (auto& offset : a_shape.material->texCoordOffset) {
				offset = to;
			}
		}

		// a sheet of light on both pages, a little above the paper
		void Lay(EffectShape& a_shape, float a_above)
		{
			for (std::size_t side = 0; side < 2; ++side) {
				const auto     out = Column(show.pages[side].rotate, 2);
				const NiPoint3 lift = out * (a_above * show.pages[side].scale);
				for (std::size_t i = 0; i < kLines; ++i) {
					const auto& line = show.lines[side][i];
					Place(a_shape.bones[side * kLines + i], line.at + lift, Normalized(line.along.Cross(out)), line.along);
				}
			}
		}

		void Nothing(RE::NiAVObject* a_bone, const NiPoint3& a_at) { Place(a_bone, a_at, {}, {}); }

		// ---- the specks

		void Born(Speck& a_speck, const NiPoint3& a_at, const NiPoint3& a_speed, float a_size, float a_life)
		{
			a_speck = { a_at, a_speed, 0.0f, a_life, a_size, Random(0.0f, 6.28f), Random(-2.5f, 2.5f), Random(0.0f, 100.0f) };
		}

		void BirthOfDust()
		{
			const float scale = show.model ? show.model->world.scale : 1.0f;
			for (; show.nextSpot < show.spots.size() && show.spots[show.nextSpot].when <= show.gone; ++show.nextSpot) {
				const auto&    spot = show.spots[show.nextSpot];
				const auto     out = show.model->world.rotate * spot.out;
				const NiPoint3 any{ Random(-1.0f, 1.0f), Random(-1.0f, 1.0f), Random(-1.0f, 1.0f) };
				const float    little = Random(0.0f, 1.0f);
				Born(show.specks[show.nextSpot], Apply(show.model->world, spot.at), out * Random(1.0f, 6.0f) + any * 3.0f + NiPoint3{ 0.0f, 0.0f, Random(1.0f, 6.0f) },
					(0.24f + 1.1f * little * little * little) * scale, Random(1.1f, 2.5f));
			}
		}

		void BirthOfMotes(float a_delta)
		{
			if (show.glow < 0.25f || show.gone > 0.7f || !show.seen) {
				return;
			}
			for (show.moteIn -= a_delta; show.moteIn <= 0.0f; show.moteIn += kMotesEvery / show.glow) {
				// (most come out of the gutter and fly further)
				const std::size_t side = dice() % 2;
				const auto&       page = show.pages[side];
				const bool        gutter = dice() % 3 != 0;
				const auto&       line = show.lines[side][gutter ? 1 : 3 + dice() % (kLines - 4)];
				const auto        out = Column(page.rotate, 2);
				const NiPoint3    aside = Normalized(line.at - show.lines[1 - side][0].at) * Random(0.0f, gutter ? 8.0f : 2.0f);
				Born(show.specks[kSpots + show.nextMote], line.at + line.along * Random(-0.45f, 0.45f) + out * (0.3f * page.scale),
					out * (gutter ? Random(8.0f, 17.0f) : Random(3.0f, 8.0f)) + aside + NiPoint3{ 0.0f, 0.0f, Random(1.0f, 4.0f) }, Random(0.25f, 0.65f) * page.scale, Random(1.2f, 2.4f));
				show.nextMote = (show.nextMote + 1) % kMotes;
			}
		}

		// up, round the place the book was, and here and there
		void Move(Speck& a_speck, float a_delta)
		{
			const auto&    p = a_speck.at;
			const float    t = show.time;
			const NiPoint3 stir{ std::sin(p.y * 0.19f + t * 1.3f + a_speck.seed * 0.03f) + 0.6f * std::sin(p.z * 0.31f - t * 0.9f),
				std::sin(p.z * 0.17f + t * 1.1f + a_speck.seed * 0.02f) + 0.6f * std::sin(p.x * 0.29f + t * 1.0f), 0.7f * std::sin(p.x * 0.21f - t * 1.2f) };
			const NiPoint3 off{ p.x - show.middle.x, p.y - show.middle.y, 0.0f };
			const NiPoint3 round = NiPoint3{ -off.y, off.x, 0.0f } * 0.35f;
			const NiPoint3 wind = stir * 5.0f + round + NiPoint3{ 0.0f, 0.0f, 9.0f };
			a_speck.speed += (wind - a_speck.speed) * (1.0f - std::exp(-1.6f * a_delta));
			a_speck.at += a_speck.speed * a_delta;
			a_speck.turn += a_speck.spin * a_delta;
			a_speck.age += a_delta;
			if (a_speck.age >= a_speck.life) {
				a_speck.life = 0.0f;
			}
		}

		float SizeNow(const Speck& a_speck)
		{
			const float at = a_speck.age / a_speck.life;
			const float twinkle = 0.88f + 0.12f * std::sin(show.time * 9.0f + a_speck.seed);
			return a_speck.size * Smooth(a_speck.age / 0.12f) * (1.0f - Smooth((at - 0.35f) / 0.65f)) * twinkle;
		}

		// ---- every frame

		void ReleaseBook()
		{
			const bool pictures = std::ranges::any_of(show.parts, [](const Part& a_part) { return a_part.swapped; });
			show.parts.clear();
			show.model.reset();
			if (pictures) {
				Pages::Close();  // (it was only these)
			}
		}

		bool Alive()
		{
			return std::ranges::any_of(show.specks, [](const Speck& a_speck) { return a_speck.life > 0.0f; });
		}

		// (asked for every frame: they are kept)
		void Swap()
		{
			for (auto& part : show.parts) {
				if (part.picture.empty()) {
					continue;
				}
				const auto texture = Pages::Dissolving(part.picture, part.cutout);
				if (texture && !part.swapped && show.spots.empty() && show.gone > 0.0f) {
					const auto material = static_cast<RE::BSLightingShaderMaterialBase*>(part.property->material);
					material->diffuseTexture.reset(texture);
					material->diffuseRenderTargetSourceIndex = -1;
					part.swapped = true;
				}
			}
		}

		void UpdateBook()
		{
			if (!show.model) {
				return;
			}
			if (!show.let || show.gone > 0.0f) {
				Swap();
			}
			if (show.gone > 0.0f && show.spots.empty()) {
				FindSpots();
				const auto ready = std::ranges::count_if(show.parts, [](const Part& a_part) { return a_part.swapped; });
				logs::debug("The tome falls apart: {} of its {} shapes bit by bit", ready, show.parts.size());
			}
			const float breath = 1.0f + 0.08f * std::sin(show.time * 2.3f) + 0.05f * std::sin(show.time * 5.1f + 1.0f);
			const float whole = Smooth(show.gone / 0.35f);
			for (auto& part : show.parts) {
				const float much = std::max(part.page ? show.glow * kPagesShine * breath : 0.0f, whole * kCoverShines);
				const float share = Clamp01(much / 0.3f);
				const auto  color = part.page ? Shade(1.2f) : Look().light;
				*part.shine = Mix({ part.shone.red * part.shoneMuch, part.shone.green * part.shoneMuch, part.shone.blue * part.shoneMuch },
					{ color.red * much, color.green * much, color.blue * much }, share);
				part.property->emissiveMult = 1.0f;
				if (part.swapped) {
					part.alpha->alphaThreshold = Dissolve::Threshold(show.gone);
				}
				if (show.gone >= 0.999f || (show.gone > 0.0f && !part.swapped && show.gone >= part.until)) {
					part.geometry->SetAppCulled(true);
				}
			}
		}

		void PoseEffects(RE::NiNode* a_stand, float a_delta)
		{
			if (show.effects->parent != a_stand) {
				if (show.effects->parent) {
					show.effects->parent->DetachChild(show.effects.get());
				}
				a_stand->AttachChild(show.effects.get(), true);
			}
			const auto     camera = RE::Main::WorldRootCamera();
			const NiPoint3 eye = camera ? camera->world.translate : show.middle + NiPoint3{ 0.0f, -100.0f, 50.0f };
			const NiPoint3 right = camera ? Column(camera->world.rotate, 2) : NiPoint3{ 1.0f, 0.0f, 0.0f };
			const NiPoint3 up = camera ? Column(camera->world.rotate, 1) : NiPoint3{ 0.0f, 0.0f, 1.0f };
			const NiPoint3 ahead = camera ? Column(camera->world.rotate, 0) : NiPoint3{ 0.0f, 1.0f, 0.0f };
			const auto     depth = [&](const NiPoint3& a_at) { return (a_at - eye).Dot(ahead); };
			const auto&    at = show.middle;
			const float    size = show.pages[0].scale;
			// (read through the eyes it is right before them: less of a haze, smaller specks)
			const float    away = Clamp01((eye.GetDistance(at) / std::max(size, 0.01f) - 35.0f) / 60.0f);
			const float    haze = std::lerp(0.3f, 1.0f, away);
			const float    shine = show.glow * (1.0f - 0.75f * Smooth(show.gone));

			BirthOfMotes(a_delta);
			if (!show.spots.empty()) {
				BirthOfDust();
			}
			for (std::size_t s = 0; s < show.dust.size(); ++s) {
				auto& shape = show.dust[s];
				bool  any = false;
				for (std::size_t i = 0; i < kDustEach; ++i) {
					auto& speck = show.specks[s * kDustEach + i];
					if (speck.life > 0.0f) {
						Move(speck, a_delta);
					}
					if (speck.life > 0.0f) {
						const float before = Smooth(Clamp01((depth(speck.at) - kNearest) / kEyeFade));  // (gone before it is cut off)
						const float wide = before * SizeNow(speck) * std::lerp(1.2f, 2.0f, away);  // (the shape fills about half of its picture)
						const float c = std::cos(speck.turn) * wide;
						const float n = std::sin(speck.turn) * wide;
						Place(shape.bones[i], speck.at, right * c + up * n, up * c - right * n);
						any = true;
					} else {
						Nothing(shape.bones[i], at);
					}
				}
				const auto& [much, which] = kDustLook[s];
				Paint(shape, Shade(which), any ? much : 0.0f);
			}

			// Out of the gutter: shafts that swing from side to side, each brighter and fainter by itself, and curtains of thin rays.
			// They lean over both pages, so they are seen from straight above too.
			const auto& [foot, gutter] = show.lines[0][0];
			const NiPoint3 along = Normalized(gutter, Column(show.pages[1].rotate, 1));
			const NiPoint3 across = Normalized(along.Cross(show.out));
			const NiPoint3 outward = Normalized(show.out - along * along.Dot(show.out), show.out);
			const auto     towards = [&](float a_side, float a_up) {
				return Normalized((outward * std::cos(a_side) + across * std::sin(a_side)) * std::cos(a_up) + along * std::sin(a_up));
			};
			const float close = std::lerp(0.55f, 1.0f, away);
			// (nothing is drawn right before the eyes: what goes there ends sooner instead of being cut off)
			const auto reach = [&](const NiPoint3& a_from, const NiPoint3& a_way, float a_tall) {
				const float nearer = -a_way.Dot(ahead);
				return nearer > 0.05f ? std::min(a_tall, std::max(depth(a_from) - kEyeRoom, 1.0f) / nearer) : a_tall;
			};
			for (std::size_t s = 0; s < show.rays.size(); ++s) {
				for (std::size_t i = 0; i < kRaysEach; ++i) {
					const auto& ray = show.ways[s * kRaysEach + i];
					const float t = show.time * ray.pace + ray.seed;
					const float alive = 0.5f + 0.5f * std::sin(t * 1.1f + ray.seed * 3.0f);
					const auto  way = towards(ray.leanX + 0.24f * std::sin(t * 0.7f) + 0.07f * std::sin(t * 1.9f), ray.leanY + 0.14f * std::cos(t * 0.53f));
					const auto  from = foot + gutter * ray.y + show.out * (0.1f * size);
					const float tall = ray.length * size * (0.3f + 0.7f * show.glow) * (0.7f + 0.3f * alive);
					Place(show.rays[s].bones[i], from, Normalized(way.Cross(eye - from), right) * (ray.width * size * (0.25f + 0.75f * alive)), way * reach(from, way, tall));
				}
				const auto  part = static_cast<float>(s);
				const float pulse = 0.85f + 0.15f * std::sin(show.time * (1.5f + 0.4f * part) + part * 2.0f);
				Paint(show.rays[s], Shade(0.8f + 0.3f * part), 1.15f * shine * pulse * close);
			}
			for (std::size_t s = 0; s < show.veils.size(); ++s) {
				const auto part = static_cast<float>(s);
				for (std::size_t i = 0; i < kVeilsEach; ++i) {
					const float lean = (static_cast<float>(i * kVeilShapes + s) + 0.5f) / static_cast<float>(kVeilsEach * kVeilShapes) * 2.0f - 1.0f;
					const float swing = 0.13f * std::sin(show.time * (0.6f + 0.17f * static_cast<float>(i)) + part * 2.4f + static_cast<float>(i) * 1.7f);
					const auto  way = towards(0.9f * lean + swing, 0.0f);
					Place(show.veils[s].bones[i], foot, gutter, way * reach(foot, way, (27.0f - 7.0f * std::abs(lean)) * size * (0.3f + 0.7f * show.glow)));
				}
				Slide(show.veils[s], show.time * (s ? -0.031f : 0.043f), 0.0f);
				Paint(show.veils[s], Shade(0.9f + 0.5f * part), 0.6f * shine * close);
			}

			// on the pages: the light between them, what runs from it over the paper, what is written there
			const float paper = show.glow * (1.0f - Smooth(show.gone / kSheetsEnd));
			const float beat = 0.5f + 0.5f * std::sin(show.time * 2.1f);
			Lay(show.flows[0], 0.18f);
			Lay(show.flows[1], 0.21f);
			Lay(show.runes, 0.24f);
			Lay(show.seam, 0.27f);
			Slide(show.flows[0], -0.11f * show.time, 0.013f * show.time);
			Slide(show.flows[1], -0.23f * show.time, -0.02f * show.time);
			Slide(show.seam, 0.0f, 0.045f * show.time);
			Paint(show.flows[0], Shade(1.0f), 0.55f * paper);
			Paint(show.flows[1], Shade(1.4f), 0.4f * paper);
			Paint(show.runes, Shade(1.35f), (0.65f + 0.25f * beat) * paper);
			Paint(show.seam, Shade(1.7f), (0.95f + 0.15f * beat) * paper);

			// round glows before the pages, a little to the eye: they aren't cut by the book then
			const float flash = show.flash;
			const auto  halo = [&](std::size_t a_index, const NiPoint3& a_at, float a_size) {
				Place(show.halos.bones[a_index], a_at + Normalized(eye - a_at) * (9.0f * haze * size), right * a_size, up * a_size);
			};
			halo(0, at + show.out * 4.0f, (56.0f + 16.0f * flash) * size);
			halo(1, foot + gutter * 0.22f, (24.0f + 10.0f * flash) * size);
			halo(2, foot - gutter * 0.22f, (24.0f + 10.0f * flash) * size);
			Paint(show.halos, Shade(0.9f), haze * (0.2f * shine + 0.24f * flash));

			show.effects->local = {};
			show.effects->SetAppCulled(false);
			if (const auto fade = show.effects->AsFadeNode()) {
				fade->GetRuntimeData().currentFade = 1.0f;
			}
			RE::NiUpdateData update{};
			show.effects->Update(update);
			show.effects->worldBound = { at, 150.0f };
			RE::BSVisit::TraverseScenegraphGeometries(show.effects.get(), [&](RE::BSGeometry* a_geometry) {
				a_geometry->worldBound = { at, 150.0f };
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}

		RE::ShadowSceneNode* Lights()
		{
			return RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
		}

		void Unlight()
		{
			if (show.light && std::exchange(show.lit, false)) {
				if (const auto lights = Lights()) {
					lights->RemoveLight(show.light.get());
				}
			}
			if (show.light && show.light->parent) {
				show.light->parent->DetachChild(show.light.get());
			}
			show.light.reset();
		}

		void UpdateLight(RE::NiNode* a_stand)
		{
			const float flicker = 1.0f + 0.06f * std::sin(show.time * 6.7f) + 0.05f * std::sin(show.time * 11.3f + 2.0f);
			const float much = (show.glow * (1.0f - 0.6f * Smooth(show.gone)) + 0.5f * show.flash) * flicker;
			if (!show.light) {
				if (much < 0.01f) {
					return;
				}
				show.light.reset(RE::NiPointLight::Create());
				if (!show.light) {
					return;
				}
				show.light->name = "CrimsonBooksTome";
			}
			auto& light = *show.light;
			if (light.parent != a_stand) {
				if (light.parent) {
					light.parent->DetachChild(&light);
				}
				a_stand->AttachChild(&light, true);
			}
			auto&      data = light.GetLightRuntimeData();
			const auto color = Mix(Look().light, Look().hot, 0.25f);
			data.ambient = {};
			data.diffuse = color;
			data.radius = { kLightRadius, kLightRadius, kLightRadius };
			data.fade = kLightPower * std::max(much, 0.0f);
			light.local.translate = show.middle + show.out * kLightAhead;
			RE::NiUpdateData update{};
			light.Update(update);
			if (!show.lit) {
				light.SetLightAttenuation(kLightRadius);
				if (const auto lights = Lights()) {
					RE::ShadowSceneNode::LIGHT_CREATE_PARAMS params{};
					params.dynamic = true;
					params.affectLand = true;
					params.affectWater = true;
					params.neverFades = true;
					params.fov = 1.0f;
					params.falloff = 1.0f;
					params.nearDistance = 5.0f;
					params.depthBias = 1.0f;
					show.lit = lights->AddLight(&light, params) != nullptr;
					if (!show.lit) {
						logs::warn("The game didn't take the tome's light");
					} else {
						logs::debug("The tome shines: {} light, {} rays and specks", Look().name, show.effects ? "with" : "without");
					}
				}
			}
		}

		void Play(RE::BSSoundHandle& a_handle, const char* a_name, float a_volume)
		{
			const auto audio = RE::BSAudioManager::GetSingleton();
			if (!audio) {
				return;
			}
			audio->GetSoundHandleByName(a_handle, a_name, 0x1A);
			if (!a_handle.IsValid()) {
				logs::debug("Sound {} not found", a_name);
				return;
			}
			a_handle.SetPosition(show.middle);
			a_handle.SetVolume(a_volume);
			a_handle.Play();
		}

		void Silence(std::uint16_t a_time)
		{
			if (std::exchange(show.sounding, false) && show.sound.IsValid()) {
				show.sound.FadeOutAndRelease(a_time);
			}
		}

		void UpdateSound()
		{
			const bool wanted = show.glowTo > 0.1f && show.gone < 0.6f;
			if (wanted && !show.sounding) {
				Play(show.sound, Look().sound, 0.0f);
				show.sounding = true;
			} else if (!wanted) {
				Silence(900);
			}
			if (show.sounding && show.sound.IsValid()) {
				show.sound.SetVolume(kSoundVolume * Clamp01(show.glow));
			}
		}
	}

	int SchoolOf(const RE::SpellItem* a_spell)
	{
		switch (a_spell ? a_spell->GetAssociatedSkill() : RE::ActorValue::kNone) {
		case RE::ActorValue::kAlteration:
			return 1;
		case RE::ActorValue::kConjuration:
			return 2;
		case RE::ActorValue::kDestruction:
			return 3;
		case RE::ActorValue::kIllusion:
			return 4;
		case RE::ActorValue::kRestoration:
			return 5;
		default:
			return 0;
		}
	}

	const char* Name(int a_school) { return kSchools[a_school].name; }

	std::string Model(int a_school) { return std::format("Clutter\\Books\\Book02\\Character Assets\\SpellTome{}.nif", kSchools[a_school].model); }

	void Take(RE::NiAVObject* a_model, int a_school)
	{
		Drop();
		if (!a_model) {
			return;
		}
		show.on = true;
		show.school = a_school;
		show.model.reset(a_model);
		TakeParts();
		if (!TakeEffects()) {
			logs::error("The tome's light can't be loaded ({}): is the mod installed whole? The book only shines", kModel);
			show.effects.reset();
		}
		for (std::size_t i = 0; i < show.ways.size(); ++i) {
			// (spread evenly, from the lower end of the gutter to the upper one and from side to side, but not one beside the other)
			auto&       ray = show.ways[i];
			const auto  count = static_cast<float>(show.ways.size());
			const float side = (static_cast<float>(i * 11 % show.ways.size()) + Random(0.2f, 0.8f)) / count * 2.0f - 1.0f;
			ray.y = ((static_cast<float>(i) + Random(0.0f, 1.0f)) / count - 0.5f) * 0.92f;
			ray.leanX = side * kFan;
			ray.leanY = ray.y * 0.9f + Random(-0.12f, 0.12f);
			ray.length = Random(24.0f, 46.0f) * (1.0f - 0.25f * std::abs(side));
			ray.width = Random(3.5f, 11.0f);
			ray.pace = Random(0.7f, 1.6f);
			ray.seed = Random(0.0f, 6.28f);
		}
	}

	void Set(float a_glow, float a_gone)
	{
		show.glowTo = Clamp01(a_glow);
		if (a_gone > 0.0f && show.gone <= 0.0f && show.on) {
			RE::BSSoundHandle sound;
			Play(sound, "UIEnchantingItemDestroy", 0.8f);
		}
		show.gone = std::max(show.gone, Clamp01(a_gone));
	}

	void Let()
	{
		show.let = true;
		show.glowTo = 0.0f;
	}

	void Drop()
	{
		Silence(150);
		Unlight();
		for (const auto& object : { show.effects.get() ? static_cast<RE::NiAVObject*>(show.effects.get()) : nullptr, show.model.get() }) {
			if (object && object->parent) {
				object->parent->DetachChild(object);
			}
		}
		ReleaseBook();
		show = {};
	}

	bool Falling() { return show.on && show.gone > 0.0f && show.model; }
	bool Busy() { return show.on; }

	void Tick(float a_delta, RE::NiNode* a_stand)
	{
		if (!show.on) {
			return;
		}
		if (!a_stand || !a_stand->parent) {
			if (show.let) {
				Drop();
			}
			return;
		}
		const float step = std::min(a_delta, 0.05f);
		show.time += step;
		show.glow = std::lerp(show.glow, show.glowTo, 1.0f - std::exp(-kGlowFollow * step));
		if (show.let && show.gone > 0.0f) {
			show.gone = std::min(show.gone + step / kLetGoTime, 1.0f);
		}
		// (the last of it goes with a flash)
		if (show.flashed >= 0.0f || show.gone >= 0.8f) {
			show.flashed = std::max(show.flashed, 0.0f) + step;
			show.flash = Smooth(show.flashed / 0.25f) * (1.0f - Smooth((show.flashed - 0.25f) / 0.8f));
		}

		if (show.model && show.model->parent && !show.model->GetAppCulled()) {
			FindPages();
		}
		if (!show.seen) {
			if (show.let) {
				Drop();
			}
			return;
		}
		UpdateBook();
		if (show.effects) {
			PoseEffects(a_stand, step);
		}
		UpdateLight(a_stand);
		UpdateSound();
		if (show.model && show.gone >= 1.0f && show.nextSpot >= show.spots.size()) {
			if (show.model->parent) {
				show.model->parent->DetachChild(show.model.get());
			}
			ReleaseBook();
			logs::debug("Nothing is left of the tome, only its specks");
		}
		if (show.let && show.glow < 0.01f && show.flash < 0.01f && (show.gone <= 0.0f || (show.gone >= 1.0f && show.flashed > 1.0f && !Alive()))) {
			logs::debug("The tome's light is out");
			Drop();
		}
	}
}
