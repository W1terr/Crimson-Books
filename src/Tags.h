#pragma once

// The tags for names and numbers in a quest's letters and notes (<Alias=Victim>, <Alias.ShortName=Client>,
// <Global=TimesHired>), replaced as the game's own book menu does it.
namespace Tags
{
	std::string Replace(const std::string& a_text, const RE::ExtraDataList* a_extra, RE::TESObjectREFR* a_ref);
}
