#include "Idles.h"

namespace Idles
{
	namespace
	{
		using RE::NiAVObject;
		using RE::NiPointer;

		// (events come on the threads that update the animations)
		std::atomic<bool> blocking{ false };

		// what an idle had put into the hands, and whether it was hidden before
		struct Prop
		{
			NiPointer<NiAVObject> model;
			bool                  hidden{ false };
			bool                  over{ false };  // its idle was stopped for the reading: it isn't shown again
		};
		std::vector<Prop>                    props;
		NiPointer<NiAVObject>                skeleton;  // the player's, and its bones for props
		std::array<NiPointer<RE::NiNode>, 4> holders;
		std::array<NiPointer<RE::NiNode>, 2> hands;

		bool StartsWith(std::string_view a_text, std::string_view a_start)
		{
			return a_text.size() >= a_start.size() && _strnicmp(a_text.data(), a_start.data(), a_start.size()) == 0;
		}

		bool Contains(std::string_view a_text, std::string_view a_part)
		{
			return !std::ranges::search(a_text, a_part, [](char a_a, char a_b) {
				return std::tolower(static_cast<unsigned char>(a_a)) == std::tolower(static_cast<unsigned char>(a_b));
			}).empty();
		}

		// an idle that starts (ending one is always welcome)
		bool StartsIdle(std::string_view a_event)
		{
			constexpr std::array kEnds{ "Stop"sv, "Exit"sv, "End"sv, "Default"sv };
			return (StartsWith(a_event, "Idle") || StartsWith(a_event, "Offset")) &&
			       std::ranges::none_of(kEnds, [&](std::string_view a_end) { return Contains(a_event, a_end); });
		}

		// what an idle does beside the body: sounds, footsteps, things for the hands
		bool FromIdle(std::string_view a_tag)
		{
			constexpr std::array kTags{ "SoundPlay"sv, "Foot"sv, "AnimObjLoad"sv, "AnimObjDraw"sv };
			return std::ranges::any_of(kTags, [&](std::string_view a_start) { return StartsWith(a_tag, a_start); });
		}

		// the player's animations are told to play something
		struct Notify
		{
			static bool thunk(RE::IAnimationGraphManagerHolder* a_this, const RE::BSFixedString& a_event)
			{
				if (blocking && a_event.c_str() && StartsIdle(a_event.c_str())) {
					logs::debug("An idle wanted to start while reading: {}", a_event.c_str());
					return false;
				}
				return func(a_this, a_event);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// ... and what the playing ones have in them
		struct GraphEvent
		{
			static RE::BSEventNotifyControl thunk(RE::BSTEventSink<RE::BSAnimationGraphEvent>* a_this, const RE::BSAnimationGraphEvent* a_event,
				RE::BSTEventSource<RE::BSAnimationGraphEvent>* a_source)
			{
				if (blocking && a_event && a_event->tag.c_str() && FromIdle(a_event->tag.c_str())) {
					return RE::BSEventNotifyControl::kContinue;
				}
				return func(a_this, a_event, a_source);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		void HideProp(const NiPointer<NiAVObject>& a_model, bool a_over)
		{
			const auto known = std::ranges::find(props, a_model, &Prop::model);
			if (known == props.end()) {
				logs::debug("An idle's '{}' hidden while reading", a_model->name.c_str() ? a_model->name.c_str() : "");
				props.push_back({ a_model, a_model->GetAppCulled(), a_over });
			} else if (!a_model->GetAppCulled()) {
				known->hidden = false;  // (the idle shows it by now)
			}
			a_model->SetAppCulled(true);
		}

		// The cups, brooms and instruments of idles hang on these bones, food and what Animated Interactions picks up (a second copy
		// of the book) right on the hands: hidden while the hands have something to read. (Not from the game's own list of them:
		// CommonLib's AnimationObjects doesn't fit 1.6.1170, reading it crashed.)
		void HideProps(bool a_standing)
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto root = player ? player->Get3D(false) : nullptr;
			if (!root) {
				return;
			}
			if (root != skeleton.get()) {
				skeleton.reset(root);
				const auto node = [&](const char* a_name) {
					const auto found = root->GetObjectByName(a_name);
					return found ? found->AsNode() : nullptr;
				};
				constexpr std::array kNames{ "AnimObjectA", "AnimObjectB", "AnimObjectL", "AnimObjectR" };
				for (std::size_t i = 0; i < holders.size(); ++i) {
					holders[i].reset(node(kNames[i]));
				}
				hands[0].reset(node("NPC L Hand [LHnd]"));
				hands[1].reset(node("NPC R Hand [RHnd]"));
			}
			for (const auto& holder : holders) {
				if (!holder) {
					continue;
				}
				for (const auto& model : holder->GetChildren()) {
					if (model) {
						HideProp(model, false);
					}
				}
			}
			for (const auto& hand : hands) {
				if (!hand) {
					continue;
				}
				for (const auto& model : hand->GetChildren()) {
					// (a loaded model, not a bone)
					if (model && model->AsFadeNode() && model->name.c_str() && StartsWith(model->name.c_str(), "AnimObject")) {
						HideProp(model, a_standing);
					}
				}
			}
		}

		void ShowProps()
		{
			for (const auto& prop : props) {
				prop.model->SetAppCulled(prop.hidden || prop.over);
			}
			props.clear();
			holders = {};
			hands = {};
			skeleton.reset();
		}
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> events{ RE::VTABLE_PlayerCharacter[2] };
		GraphEvent::func = events.write_vfunc(0x01, GraphEvent::thunk);
		REL::Relocation<std::uintptr_t> graph{ RE::VTABLE_PlayerCharacter[3] };
		Notify::func = graph.write_vfunc(0x01, Notify::thunk);
		logs::info("Hooked the player's animation events (no idles while reading)");
	}

	void Tick(bool a_reading, bool a_standing)
	{
		blocking = a_reading && a_standing;
		if (a_reading) {
			HideProps(a_standing);
		} else if (skeleton) {
			ShowProps();
		}
	}
}
