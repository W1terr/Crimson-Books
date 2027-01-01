#pragma once

// A skin names its bones by bare pointers: nothing keeps those nodes alive. Animated Interactions hangs only the shape of a picked
// up book in the hand and throws away the copy its bones belong to; reading the name of such a bone crashed. So nothing of a bone is
// read before it is found here, among the nodes that are there now.
class SkinNodes
{
public:
	explicit SkinNodes(RE::NiAVObject* a_root) { Add(a_root); }

	bool Has(const RE::NiAVObject* a_node) const { return nodes.contains(a_node); }

private:
	void Add(RE::NiAVObject* a_object)
	{
		if (!a_object) {
			return;
		}
		nodes.insert(a_object);
		if (auto* const node = a_object->AsNode()) {
			for (const auto& child : node->GetChildren()) {
				Add(child.get());
			}
		}
	}

	std::unordered_set<const RE::NiAVObject*> nodes;
};
