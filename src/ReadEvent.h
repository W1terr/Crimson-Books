#pragma once

// Quests hear that something is read by their scripts' OnRead. The game sends it from its Book Menu, which never opens here.
// Who has to hear it depends on where the item is:
// - lying in the world, or carried and still the same reference (the letters of quests): that reference and its aliases,
// - carried, with a script of its own (Eltrys' note, the cultists' orders): "item n in the player's container".
namespace ReadEvent
{
	struct Listeners
	{
		RE::FormID                          book{ 0 };
		RE::ObjectRefHandle                 ref;      // the item's own reference
		std::vector<std::uint16_t>          items;    // which items of the player's they are
		std::vector<const RE::BGSBaseAlias*> aliases;
		bool                                world{ false };
	};

	// while the book is opened (the inventory's data is only good then)
	Listeners Find(RE::TESObjectBOOK* a_book, const RE::ExtraDataList* a_extra, RE::TESObjectREFR* a_ref);

	void Tell(const Listeners& a_listeners);  // main thread

	bool Scripted(const RE::TESObjectREFR& a_ref);  // scripts of its own, or a quest's
}
