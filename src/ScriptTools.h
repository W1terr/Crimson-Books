#pragma once

// Other mods' scripts, as the game runs them. Main thread.
namespace ScriptTools
{
	using Script = RE::BSTSmartPointer<RE::BSScript::Object>;

	// the script with this name on a form or a quest's alias (null: it has none)
	inline Script Find(RE::VMTypeID a_type, const void* a_of, const char* a_name)
	{
		Script     script;
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		const auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
		if (policy && a_of) {
			if (const auto handle = policy->GetHandleForObject(a_type, a_of); handle != policy->EmptyHandle()) {
				vm->FindBoundObject(handle, a_name, script);
			}
		}
		return script;
	}

	inline Script OnAlias(const RE::TESQuest* a_quest, const char* a_name)
	{
		if (a_quest) {
			for (const auto alias : a_quest->aliases) {
				if (const auto script = alias ? Find(alias->GetVMTypeID(), alias, a_name) : Script{}) {
					return script;
				}
			}
		}
		return {};
	}

	template <class T>
	T* Property(const Script& a_script, const char* a_name)
	{
		const auto value = a_script ? a_script->GetProperty(a_name) : nullptr;
		return value && value->IsObject() ? value->Unpack<T*>() : nullptr;
	}

	inline float Value(const RE::TESGlobal* a_global) { return a_global ? a_global->value : 0.0f; }

	// writes a_call into a_to when a function called is through (on whatever thread the scripts run)
	struct Done : RE::BSScript::IStackCallbackFunctor
	{
		Done(std::atomic<int>& a_to, int a_call) :
			to(a_to), call(a_call) {}
		void operator()(RE::BSScript::Variable) override { to = call; }
		void SetObject(const Script&) override {}

		std::atomic<int>& to;
		int               call;
	};
}
