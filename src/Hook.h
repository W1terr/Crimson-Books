#pragma once

namespace Hook
{
	// Hooks a game function at its start. a_original calls the function as it was before; it is set before the hook is in place
	// (another thread may come through at once).
	bool AttachTo(std::uintptr_t a_function, void* a_detour, void** a_original, const char* a_name);

	template <class F>
	bool Attach(F*& a_original, F* a_detour, REL::RelocationID a_id, const char* a_name)
	{
		return AttachTo(a_id.address(), reinterpret_cast<void*>(a_detour), reinterpret_cast<void**>(&a_original), a_name);
	}

	// whose code this is: the loaded file it lies in (an HMODULE, nullptr: none), and that one's name
	void*       ModuleOf(const void* a_address);
	std::string NameOf(void* a_module);
}
