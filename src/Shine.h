#pragma once

#include "MathUtil.h"

// Light that is seen: shapes of ours from a model (each quad or line of them on a bone of its own, posed every frame) and a lamp that
// shines on what is around. Used by the spell tomes (Tome.cpp), the light spell over a page
// (BookLight.cpp) and the golden shimmer (PageGlint.cpp). Main thread.
namespace Shine
{
	using namespace MathUtil;
	using Color = RE::NiColor;

	inline Color Mix(const Color& a_from, const Color& a_to, float a_t)
	{
		return { std::lerp(a_from.red, a_to.red, a_t), std::lerp(a_from.green, a_to.green, a_t), std::lerp(a_from.blue, a_to.blue, a_t) };
	}

	struct EffectShape
	{
		RE::NiAVObject*              shape{ nullptr };
		RE::BSEffectShaderMaterial*  material{ nullptr };
		std::vector<RE::NiAVObject*> bones;
	};

	inline RE::BSEffectShaderProperty* EffectOf(RE::NiAVObject* a_object)
	{
		const auto geometry = a_object ? a_object->AsGeometry() : nullptr;
		const auto property = geometry ? geometry->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
		return property ? netimmerse_cast<RE::BSEffectShaderProperty*>(property) : nullptr;
	}

	// a copy of a model of ours (a_original: kept by the caller, loaded the first time); null: it can't be had
	inline RE::NiPointer<RE::NiNode> CopyOf(const char* a_model, RE::NiPointer<RE::NiNode>& a_original)
	{
		if (!a_original) {
			if (RE::BSModelDB::Demand(a_model, a_original, RE::BSModelDB::DBTraits::ArgsType{}) != RE::BSResource::ErrorCode::kNone || !a_original) {
				a_original.reset();
				return nullptr;
			}
		}
		const auto copy = a_original->Clone();
		return RE::NiPointer<RE::NiNode>(copy ? netimmerse_cast<RE::NiNode*>(copy) : nullptr);
	}

	// A shape of the copy gets a material of its own. Its bones are named like it, with a number.
	inline bool TakeEffect(RE::NiNode* a_copy, RE::NiNode* a_original, EffectShape& a_out, const std::string& a_name, int a_bones)
	{
		const RE::BSFixedString name(a_name);
		a_out = {};
		a_out.shape = a_copy->GetObjectByName(name);
		const auto mine = EffectOf(a_out.shape);
		const auto theirs = EffectOf(a_original->GetObjectByName(name));
		// (drawn shapes must never share a shader property: the renderer keeps its passes in it and loops)
		if (!mine || !mine->material || !theirs || mine == theirs) {
			return false;
		}
		// (the renderer reads how much is shown from it, without asking whether there is one; a copy's is still the original's)
		mine->fadeNode = a_copy->AsFadeNode();
		if (!mine->fadeNode) {
			return false;
		}
		mine->SetMaterial(theirs->material, true);
		a_out.material = static_cast<RE::BSEffectShaderMaterial*>(mine->material);
		for (int i = 0; i < a_bones; ++i) {
			const auto bone = a_copy->GetObjectByName(RE::BSFixedString(std::format("{}_{:02}", a_name, i)));
			if (!bone) {
				return false;
			}
			a_out.bones.push_back(bone);
		}
		return a_out.material != theirs->material;
	}

	inline void Paint(EffectShape& a_shape, const Color& a_color, float a_much)
	{
		const bool any = a_much > 0.004f;
		a_shape.shape->SetAppCulled(!any);
		if (any) {
			a_shape.material->baseColor = { a_color.red, a_color.green, a_color.blue, 1.0f };
			a_shape.material->baseColorScale = a_much;
		}
	}

	// a quad: its middle (a ray's foot), its sides with their lengths
	inline void Place(RE::NiAVObject* a_bone, const NiPoint3& a_at, const NiPoint3& a_x, const NiPoint3& a_y)
	{
		a_bone->local.translate = a_at;
		a_bone->local.rotate = FromColumns(a_x, a_y, Normalized(a_x.Cross(a_y)));
		a_bone->local.scale = 1.0f;
	}

	inline void Nothing(RE::NiAVObject* a_bone, const NiPoint3& a_at) { Place(a_bone, a_at, {}, {}); }

	// the texture runs over the shape
	inline void Slide(EffectShape& a_shape, float a_u, float a_v)
	{
		const RE::NiPoint2 to{ a_u - std::floor(a_u), a_v - std::floor(a_v) };
		for (auto& offset : a_shape.material->texCoordOffset) {
			offset = to;
		}
	}

	inline void TakeDown(RE::NiAVObject* a_object)
	{
		if (a_object && a_object->parent) {
			a_object->parent->DetachChild(a_object);
		}
	}

	// the copy hangs on a_stand (a node whose space is the world's)
	inline void Hang(RE::NiAVObject* a_object, RE::NiNode* a_stand)
	{
		if (a_object->parent != a_stand) {
			TakeDown(a_object);
			a_stand->AttachChild(a_object, true);
		}
	}

	// every bone has its place: the shapes are shown, and not left out for being out of sight while a_at is seen
	inline void Reveal(RE::NiNode* a_copy, const NiPoint3& a_at, float a_radius)
	{
		a_copy->local = {};
		a_copy->SetAppCulled(false);
		if (const auto fade = a_copy->AsFadeNode()) {
			fade->GetRuntimeData().currentFade = 1.0f;
		}
		RE::NiUpdateData update{};
		a_copy->Update(update);
		a_copy->worldBound = { a_at, a_radius };
		RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* a_geometry) {
			a_geometry->worldBound = { a_at, a_radius };
			return RE::BSVisit::BSVisitControl::kContinue;
		});
	}

	// ---- the lamp

	struct Lamp
	{
		RE::NiPointer<RE::NiPointLight> light;
		bool                            lit{ false };  // the game has it
	};

	inline RE::ShadowSceneNode* Lights()
	{
		return RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
	}

	// true: it has just been lit
	inline bool Light(Lamp& a_lamp, RE::NiNode* a_stand, const char* a_name, const NiPoint3& a_at, const Color& a_color, float a_radius, float a_power)
	{
		if (!a_lamp.light) {
			a_lamp.light.reset(RE::NiPointLight::Create());
			if (!a_lamp.light) {
				return false;
			}
			a_lamp.light->name = a_name;
		}
		auto& light = *a_lamp.light;
		Hang(&light, a_stand);
		auto& data = light.GetLightRuntimeData();
		data.ambient = {};
		data.diffuse = a_color;
		data.radius = { a_radius, a_radius, a_radius };
		data.fade = std::max(a_power, 0.0f);
		light.local.translate = a_at;
		RE::NiUpdateData update{};
		light.Update(update);
		if (a_lamp.lit) {
			return false;
		}
		light.SetLightAttenuation(a_radius);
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
			a_lamp.lit = lights->AddLight(&light, params) != nullptr;
			if (!a_lamp.lit) {
				logs::warn("The game didn't take the light {}", a_name);
			}
		}
		return a_lamp.lit;
	}

	inline void PutOut(Lamp& a_lamp)
	{
		if (a_lamp.light && std::exchange(a_lamp.lit, false)) {
			if (const auto lights = Lights()) {
				lights->RemoveLight(a_lamp.light.get());
			}
		}
		TakeDown(a_lamp.light.get());
		a_lamp.light.reset();
	}

	// ---- what is heard

	// a_sound, or (none) the one with this name
	inline void Play(RE::BSSoundHandle& a_handle, RE::BSISoundDescriptor* a_sound, const char* a_name, float a_volume, const NiPoint3& a_at)
	{
		const auto audio = RE::BSAudioManager::GetSingleton();
		if (!audio || (!a_sound && !a_name)) {
			return;
		}
		if (a_sound) {
			audio->GetSoundHandle(a_handle, a_sound, 0x1A);
		} else {
			audio->GetSoundHandleByName(a_handle, a_name, 0x1A);
		}
		if (!a_handle.IsValid()) {
			logs::debug("Sound {} not found", a_name ? a_name : "of the spell");
			return;
		}
		a_handle.SetPosition(a_at);
		a_handle.SetVolume(a_volume);
		a_handle.Play();
	}
}
