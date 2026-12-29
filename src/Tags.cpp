#include "Tags.h"

namespace Tags
{
	namespace
	{
		bool Same(std::string_view a_a, std::string_view a_b)
		{
			return std::ranges::equal(a_a, a_b, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
		}

		struct Source
		{
			RE::TESQuest*                    quest{ nullptr };
			const RE::BGSQuestInstanceText*  instance{ nullptr };
		};

		// whose quest's letter it is
		std::vector<Source> Sources(const RE::ExtraDataList* a_extra, const RE::TESObjectREFR* a_ref)
		{
			std::vector<Source> sources;
			const auto          add = [&](RE::TESQuest* a_quest, std::int32_t a_instance) {
				if (!a_quest || std::ranges::any_of(sources, [&](const Source& a_source) { return a_source.quest == a_quest; })) {
					return;
				}
				const auto number = a_instance >= 0 ? static_cast<std::uint32_t>(a_instance) : a_quest->currentInstanceID;
				Source     source{ a_quest };
				for (const auto* const instance : a_quest->instanceData) {
					if (instance && instance->id == number) {
						source.instance = instance;
					}
				}
				sources.push_back(source);
			};
			for (const auto* const list : { a_extra, a_ref ? &a_ref->extraList : nullptr }) {
				if (!list) {
					continue;
				}
				if (const auto* const display = list->GetByType<RE::ExtraTextDisplayData>()) {
					add(display->ownerQuest, display->ownerInstance.underlying());
				}
				if (const auto* const aliases = list->GetByType<RE::ExtraAliasInstanceArray>()) {
					const RE::BSReadLockGuard guard(aliases->lock);
					for (const auto* const alias : aliases->aliases) {
						if (alias) {
							add(alias->quest, -1);
						}
					}
				}
			}
			return sources;
		}

		std::string Pronoun(std::string_view a_kind, const RE::TESObjectREFR* a_ref)
		{
			const auto* const base = a_ref && a_ref->GetBaseObject() ? a_ref->GetBaseObject()->As<RE::TESNPC>() : nullptr;
			if (!base) {
				return {};
			}
			const bool  woman = base->IsFemale();
			std::string word = Same(a_kind, "Pronoun") || Same(a_kind, "PronounCap")       ? woman ? "she" : "he" :
			                   Same(a_kind, "PronounObj") || Same(a_kind, "PronounObjCap") ? woman ? "her" : "him" :
			                   Same(a_kind, "PronounPos") || Same(a_kind, "PronounPosCap") ? woman ? "her" : "his" :
			                   Same(a_kind, "PronounPosObj")                              ? woman ? "hers" : "his" :
			                   Same(a_kind, "PronounRef")                                 ? woman ? "herself" : "himself" :
			                                                                                 "";
			if (!word.empty() && a_kind.ends_with("Cap")) {
				word[0] = static_cast<char>(word[0] - 32);
			}
			return word;
		}

		std::optional<std::string> Alias(std::string_view a_kind, std::string_view a_name, const std::vector<Source>& a_sources)
		{
			for (const auto& source : a_sources) {
				for (auto* const alias : source.quest->aliases) {
					if (!alias || !Same(alias->aliasName.c_str(), a_name)) {
						continue;
					}
					RE::TESObjectREFR* ref = nullptr;
					if (alias->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
						ref = static_cast<RE::BGSRefAlias*>(alias)->GetReference();
					}
					if (a_kind.size() >= 7 && Same(a_kind.substr(0, 7), "Pronoun")) {
						if (auto word = Pronoun(a_kind, ref); !word.empty()) {
							return word;
						}
					}
					const auto* const person = ref && ref->GetBaseObject() ? ref->GetBaseObject()->As<RE::TESNPC>() : nullptr;
					if (Same(a_kind, "ShortName") && person && !person->shortName.empty()) {
						return person->shortName.c_str();
					}
					if (source.instance) {
						for (const auto& kept : source.instance->stringData) {
							const auto* const form = kept.aliasID == alias->aliasID ? RE::TESForm::LookupByID(kept.fullNameFormID) : nullptr;
							if (const char* const name = form ? form->GetName() : nullptr; name && *name) {
								return name;
							}
						}
					}
					if (const char* const name = ref ? ref->GetDisplayFullName() : nullptr; name && *name) {
						return name;
					}
				}
			}
			// (a letter found in the world may belong to no quest: this one is you all the same)
			if (auto* const player = Same(a_name, "Player") ? RE::PlayerCharacter::GetSingleton() : nullptr) {
				if (auto word = Pronoun(a_kind, player); !word.empty()) {
					return word;
				}
				if (const char* const name = player->GetDisplayFullName(); name && *name) {
					return name;
				}
			}
			return std::nullopt;
		}

		std::optional<std::string> Global(std::string_view a_name, const std::vector<Source>& a_sources)
		{
			const auto* const global = RE::TESForm::LookupByEditorID<RE::TESGlobal>(std::string(a_name));
			if (!global) {
				return std::nullopt;
			}
			float value = global->value;
			for (const auto& source : a_sources) {
				if (source.instance) {
					for (const auto& kept : source.instance->valueData) {
						value = kept.global == global ? kept.value : value;
					}
				}
			}
			return std::format("{}", static_cast<long long>(std::llround(value)));
		}
	}

	std::string Replace(const std::string& a_text, const RE::ExtraDataList* a_extra, RE::TESObjectREFR* a_ref)
	{
		std::vector<Source> sources;
		bool                looked = false;
		std::string         text;
		std::size_t         at = 0;
		for (std::size_t open; (open = a_text.find('<', at)) != std::string::npos;) {
			const auto close = a_text.find('>', open);
			if (close == std::string::npos) {
				break;
			}
			text.append(a_text, at, open - at);
			const std::string_view tag(a_text.data() + open + 1, close - open - 1);
			at = close + 1;
			const auto equals = tag.find('=');
			const auto word = tag.substr(0, equals);
			const bool alias = equals != std::string_view::npos && (Same(word, "Alias") || (word.size() > 6 && Same(word.substr(0, 6), "Alias.")));
			const bool global = equals != std::string_view::npos && (Same(word, "Global") || (word.size() > 7 && Same(word.substr(0, 7), "Global.")));
			if (!alias && !global) {
				text.append(a_text, open, close + 1 - open);
				continue;
			}
			if (!std::exchange(looked, true)) {
				sources = Sources(a_extra, a_ref);
			}
			const auto name = tag.substr(equals + 1);
			const auto found = alias ? Alias(word.size() > 6 ? word.substr(6) : std::string_view{}, name, sources) : Global(name, sources);
			if (found) {
				text += *found;
			} else {
				logs::warn("The tag <{}> of this text couldn't be replaced ({} quests looked at)", tag, sources.size());
			}
		}
		text.append(a_text, std::min(at, a_text.size()), std::string::npos);
		return text;
	}
}
