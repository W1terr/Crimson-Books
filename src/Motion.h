#pragma once

// TAA, DLSS and Community Shaders tell how a rigid mesh moved by where it was drawn last frame: NiAVObject::previousWorld, which
// NiAVObject::Update fills with the pose it replaces. A second Update within one frame puts a pose there that was never on the
// screen: weapons on the body flickered, smeared from where the game's animation had them to where the reading pose has them.
// Remember() before such updates, GiveBack() after them.
class KeepMotion
{
public:
	void Remember(RE::NiAVObject* a_root)
	{
		kept.clear();
		Add(a_root);
	}

	// how far off a rigid mesh would have been at most
	float GiveBack()
	{
		float most = 0.0f;
		for (const auto& one : kept) {
			if (const auto geometry = one.object->AsGeometry(); geometry && !geometry->GetGeometryRuntimeData().skinInstance) {
				most = std::max(most, one.drawn.translate.GetDistance(one.object->previousWorld.translate));
			}
			one.object->previousWorld = one.drawn;
			one.object->lastUpdatedFrameCounter = one.frame;
		}
		kept.clear();
		return most;
	}

private:
	struct Kept
	{
		RE::NiAVObject* object;
		RE::NiTransform drawn;
		std::uint32_t   frame;
	};

	void Add(RE::NiAVObject* a_object)
	{
		if (!a_object) {
			return;
		}
		kept.push_back({ a_object, a_object->previousWorld, a_object->lastUpdatedFrameCounter });
		if (auto* const node = a_object->AsNode()) {
			for (const auto& child : node->GetChildren()) {
				Add(child.get());
			}
		}
	}

	std::vector<Kept> kept;
};
