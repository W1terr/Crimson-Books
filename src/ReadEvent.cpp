#include "ReadEvent.h"

namespace ReadEvent
{
	namespace
	{
		using Sink = RE::BSTEventSink<RE::TESBookReadEvent>;

		// what an item in the inventory is to the scripts; false: nothing special
		bool Look(const RE::ExtraDataList& a_extra, Listeners& a_out)
		{
			bool found = false;
			if (const auto own = a_extra.GetByType<RE::ExtraReferenceHandle>(); own && own->containerRef.get()) {
				a_out.ref = own->containerRef;
				found = true;
			}
			if (const auto unique = a_extra.GetByType<RE::ExtraUniqueID>(); unique && unique->uniqueID != 0) {
				a_out.items.push_back(unique->uniqueID);
				found = true;
			}
			if (const auto aliases = a_extra.GetByType<RE::ExtraAliasInstanceArray>()) {
				RE::BSReadLockGuard guard(aliases->lock);
				for (const auto* instance : aliases->aliases) {
					if (instance && instance->alias) {
						a_out.aliases.push_back(instance->alias);
						found = true;
					}
				}
			}
			return found;
		}

		// The player's item with this number, as the scripts know it: the container's form in the lower half, the number above that, and
		// a mark at the top that says it is an item (without it the same number is a quest's alias). The game's own description of a
		// handle tells which mark that is.
		std::optional<RE::VMHandle> ItemHandle(const RE::BSScript::IObjectHandlePolicy& a_policy, std::uint16_t a_item)
		{
			constexpr RE::VMHandle kMarks = 8;
			const auto             plain = static_cast<RE::VMHandle>(RE::PlayerCharacter::GetSingleton()->GetFormID()) | static_cast<RE::VMHandle>(a_item) << 32;
			for (RE::VMHandle mark = 1; mark < kMarks; ++mark) {
				const auto        handle = plain | mark << 48;
				RE::BSFixedString text;
				a_policy.ConvertHandleToString(handle, text);
				if (text.c_str() && std::string_view(text.c_str()).starts_with("Item ")) {
					return handle;
				}
			}
			return std::nullopt;
		}

		// The other listeners (statistics, other mods) get the event as before. The game's script machine is left out: it is told
		// directly, who hears it doesn't depend on what it makes of an item in the inventory. (a_vm: null, it isn't left out)
		void TellOthers(const Listeners& a_listeners, RE::SkyrimVM* a_vm)
		{
			const auto  holder = RE::ScriptEventSourceHolder::GetSingleton();
			auto* const source = holder ? holder->GetEventSource<RE::TESBookReadEvent>() : nullptr;
			if (!source) {
				return;
			}
			RE::TESBookReadEvent event{};
			event.baseFormID = a_listeners.book;
			if (a_listeners.world) {
				event.ref = a_listeners.ref.get();
			}
			if (!event.ref) {
				event.ref.reset(RE::PlayerCharacter::GetSingleton());
				event.uniqueID = a_listeners.items.empty() ? std::uint16_t{ 0 } : a_listeners.items.front();
			}
			Sink* const        scripts = static_cast<Sink*>(a_vm);
			std::vector<Sink*> sinks;
			{
				RE::BSSpinLockGuard guard(source->lock);
				sinks.assign(source->sinks.begin(), source->sinks.end());
			}
			for (auto* const sink : sinks) {
				if (sink && sink != scripts && sink->ProcessEvent(&event, source) == RE::BSEventNotifyControl::kStop) {
					break;
				}
			}
		}
	}

	Listeners Find(RE::TESObjectBOOK* a_book, const RE::ExtraDataList* a_extra, RE::TESObjectREFR* a_ref)
	{
		Listeners result;
		result.book = a_book ? a_book->GetFormID() : 0;
		if (a_ref) {
			result.ref = a_ref->CreateRefHandle();
			result.world = true;
			return result;
		}
		if (a_extra && Look(*a_extra, result)) {
			return result;
		}
		// (the menu may show another one of the same books)
		const auto player = RE::PlayerCharacter::GetSingleton();
		const auto changes = player ? player->GetInventoryChanges() : nullptr;
		if (changes && changes->entryList) {
			for (const auto* entry : *changes->entryList) {
				if (!entry || entry->object != a_book || !entry->extraLists) {
					continue;
				}
				for (const auto* extra : *entry->extraLists) {
					if (extra && Look(*extra, result)) {
						return result;
					}
				}
			}
		}
		return result;
	}

	bool Scripted(const RE::TESObjectREFR& a_ref)
	{
		if (a_ref.extraList.HasType<RE::ExtraAliasInstanceArray>()) {
			return true;
		}
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		const auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
		if (!policy) {
			return true;
		}
		const auto               handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(a_ref.GetFormType()), &a_ref);
		const RE::BSSpinLockGuard guard(vm->attachedScriptsLock);
		const auto               it = vm->attachedScripts.find(handle);
		return it != vm->attachedScripts.end() && !it->second.empty();
	}

	void Tell(const Listeners& a_listeners)
	{
		const auto vm = RE::SkyrimVM::GetSingleton();
		const auto impl = vm ? vm->GetVMRuntimeData().impl.get() : nullptr;
		const auto policy = impl ? impl->GetObjectHandlePolicy() : nullptr;
		if (!policy) {
			return;
		}
		std::vector<RE::VMHandle> items;
		for (const auto item : a_listeners.items) {
			if (const auto handle = ItemHandle(*policy, item)) {
				items.push_back(*handle);
			}
		}
		const bool unknown = items.size() != a_listeners.items.size();
		if (unknown) {
			logs::warn("Read: {:08X}, the game doesn't say how its scripts know an item: they hear it the usual way", a_listeners.book);
			items.clear();
		}
		TellOthers(a_listeners, unknown ? nullptr : vm);

		RE::BSFixedString                   name{ "OnRead" };
		RE::BSScript::ZeroFunctionArguments none;
		std::vector<std::string>            told;
		const auto                          note = [&](RE::VMHandle a_handle) {
            RE::BSFixedString text;
            policy->ConvertHandleToString(a_handle, text);
            told.push_back(std::format("{} <{:016X}>", text.c_str() ? text.c_str() : "?", a_handle));
		};

		const auto                           ref = a_listeners.ref.get();
		std::vector<const RE::BGSBaseAlias*> relayed;
		if (ref) {
			const auto handle = policy->GetHandleForObject(ref->GetFormType(), ref.get());
			// (its aliases are told with it)
			if (const auto aliases = ref->extraList.GetByType<RE::ExtraAliasInstanceArray>()) {
				RE::BSReadLockGuard guard(aliases->lock);
				for (const auto* instance : aliases->aliases) {
					if (instance) {
						relayed.push_back(instance->alias);
					}
				}
			}
			vm->SendAndRelayEvent(handle, &name, &none, nullptr);
			note(handle);
		}
		for (const auto* const alias : a_listeners.aliases) {
			if (!std::ranges::contains(relayed, alias)) {
				const auto handle = policy->GetHandleForObject(alias->GetVMTypeID(), alias);
				impl->SendEvent(handle, name, &none);
				note(handle);
			}
		}
		for (const auto handle : items) {
			impl->SendEvent(handle, name, &none);
			note(handle);
		}

		std::string list;
		for (const auto& one : told) {
			list += (list.empty() ? "" : ", ") + one;
		}
		logs::info("Read: {:08X}, told its scripts: {}", a_listeners.book, list.empty() ? unknown ? "-" : "it has none" : list);
	}
}
