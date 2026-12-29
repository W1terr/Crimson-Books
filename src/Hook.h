#pragma once

namespace Hook
{
	// Hooks a game function at its start and returns what calls the function as it was before (nullptr: it didn't work).
	void* AttachTo(std::uintptr_t a_function, void* a_detour, const char* a_name);

	template <class F>
	bool Attach(F*& a_original, F* a_detour, REL::RelocationID a_id, const char* a_name)
	{
		a_original = reinterpret_cast<F*>(AttachTo(a_id.address(), reinterpret_cast<void*>(a_detour), a_name));
		return a_original != nullptr;
	}
}
