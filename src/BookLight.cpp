#include "BookLight.h"

#include "Shine.h"

#include <random>

namespace BookLight
{
	using namespace Shine;

	namespace
	{
		using Color = RE::NiColor;

		constexpr const char* kModel = "CrimsonBooks\\Light.nif";
		constexpr RE::FormID  kCandlelight = 0x00043324;
		constexpr RE::FormID  kMagelight = 0x00043323;
		constexpr const char* kHandSound = "MAGAlterationLightDrawSheatheLPMSD";  // (if the spell has none of its own)

		constexpr float kHandFollow = 9.0f;    // it comes and goes (a second)
		constexpr float kLitIn = 3.2f;
		constexpr float kLitOut = 2.4f;
		constexpr float kSteady = 9.0f;        // the light over the page goes along with it
		constexpr float kFar = 60.0f;          // it was moved there
		constexpr float kLightRadius = 190.0f;  // units
		constexpr float kLightPower = 1.05f;
		constexpr float kInHandPower = 0.55f;
		constexpr float kPageAhead = 11.0f;    // the lamp: before the page
		constexpr float kPageAbove = 3.0f;
		constexpr float kWispAbove = 2.6f;     // the little light that is seen: over the upper edge
		constexpr float kWispAhead = 4.5f;
		constexpr float kInPalm = 2.6f;        // the magic: so far from the palm
		constexpr float kHandVolume = 0.5f;
		constexpr float kCastVolume = 0.45f;
		constexpr float kMotesEvery = 0.05f;      // seconds, in the hand
		constexpr float kWispMotesEvery = 0.3f;

		struct Look
		{
			Color light{ 0.72f, 0.86f, 1.0f };
			Color deep{ 0.3f, 0.48f, 0.9f };
			Color hot{ 0.94f, 0.97f, 1.0f };
		};

		struct Mote
		{
			NiPoint3 at;
			NiPoint3 speed;
			float    age{ 0.0f };
			float    life{ 0.0f };  // 0: none
			float    size{ 0.0f };
			float    seed{ 0.0f };
		};

		struct Show
		{
			bool                      on{ false };
			bool                      let{ false };
			bool                      placed{ false };
			bool                      shone{ false };  // (there was something to see)
			Look                      look;
			Scene                     scene;
			NiPoint3                  page;  // (follows)
			NiPoint3                  wisp;
			RE::NiPointer<RE::NiNode> effects;
			EffectShape               handGlow;
			EffectShape               handRays;
			EffectShape               swirl;
			EffectShape               wispGlow;
			EffectShape               motes;
			std::array<Mote, kMotes>  specks;
			std::size_t               next{ 0 };
			float                     handMoteIn{ 0.0f };
			float                     wispMoteIn{ 0.0f };
			Lamp                      lamp;
			RE::BSISoundDescriptor*   handSound{ nullptr };
			RE::BSISoundDescriptor*   castSound{ nullptr };
			RE::BSSoundHandle         sound;
			bool                      sounding{ false };
			bool                      cast{ false };
			float                     handTo{ 0.0f };
			float                     hand{ 0.0f };
			float                     litTo{ 0.0f };
			float                     lit{ 0.0f };
			float                     way{ 0.0f };  // from the palm to its place over the page
			float                     time{ 0.0f };
		};
		Show             show;
		auto&            original = *new RE::NiPointer<RE::NiNode>;  // (never freed: the game is gone before us)
		std::minstd_rand dice{ 20270101 };

		float Random(float a_from, float a_to) { return std::uniform_real_distribution<float>(a_from, a_to)(dice); }

		// ---- the spell

		const RE::EffectSetting* LightOf(const RE::SpellItem* a_spell)
		{
			if (!a_spell) {
				return nullptr;
			}
			for (const auto* effect : a_spell->effects) {
				if (effect && effect->baseEffect && effect->baseEffect->HasArchetype(RE::EffectSetting::Archetype::kLight)) {
					return effect->baseEffect;
				}
			}
			return nullptr;
		}

		bool IsLightSpell(const RE::SpellItem* a_spell)
		{
			if (!a_spell || a_spell->GetSpellType() != RE::MagicSystem::SpellType::kSpell || a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConstantEffect) {
				return false;
			}
			const auto* effect = LightOf(a_spell);
			return effect && !effect->IsHostile();
		}

		Look LookOf(const RE::EffectSetting* a_effect)
		{
			Look        look;
			const auto* form = a_effect ? a_effect->data.associatedForm : nullptr;
			const auto* light = form ? form->As<RE::TESObjectLIGH>() : nullptr;
			if (light) {
				const auto& own = light->data.color;
				const Color color{ static_cast<float>(own.red) / 255.0f, static_cast<float>(own.green) / 255.0f, static_cast<float>(own.blue) / 255.0f };
				if (const float most = std::max({ color.red, color.green, color.blue }); most > 0.1f) {
					// (to read by: never without one of the three colors)
					const Color full{ color.red / most, color.green / most, color.blue / most };
					look.light = Mix(full, { 1.0f, 1.0f, 1.0f }, 0.2f);
					look.deep = { full.red * 0.75f, full.green * 0.75f, full.blue * 0.75f };
					look.hot = Mix(full, { 1.0f, 1.0f, 1.0f }, 0.75f);
				}
			}
			return look;
		}

		RE::BSISoundDescriptor* SoundOf(const RE::EffectSetting* a_effect, std::initializer_list<RE::MagicSystem::SoundID> a_wanted)
		{
			if (a_effect) {
				for (const auto id : a_wanted) {
					for (const auto& pair : a_effect->effectSounds) {
						if (pair.id == id && pair.sound) {
							return pair.sound;
						}
					}
				}
			}
			return nullptr;
		}

		// ---- what is heard

		void Silence(std::uint16_t a_time)
		{
			if (std::exchange(show.sounding, false) && show.sound.IsValid()) {
				show.sound.FadeOutAndRelease(a_time);
			}
		}

		void UpdateSound()
		{
			if (show.handTo > 0.1f && !show.sounding) {
				Play(show.sound, show.handSound, kHandSound, 0.0f, show.scene.hand);
				show.sounding = true;
			} else if (show.handTo <= 0.1f) {
				Silence(500);
			}
			if (show.sounding && show.sound.IsValid()) {
				show.sound.SetPosition(show.scene.hand);
				show.sound.SetVolume(kHandVolume * Clamp01(show.hand));
			}
			if (show.litTo > 0.5f && !std::exchange(show.cast, true)) {
				RE::BSSoundHandle once;
				Play(once, show.castSound, nullptr, kCastVolume, show.scene.hand);
			} else if (show.litTo <= 0.5f) {
				show.cast = false;
			}
		}

		// ---- what is seen

		bool TakeEffects()
		{
			show.effects = CopyOf(kModel, original);
			const auto take = [](EffectShape& a_out, const char* a_name, int a_bones) { return TakeEffect(show.effects.get(), original.get(), a_out, a_name, a_bones); };
			return show.effects && take(show.handGlow, "HandGlow", kGlowsEach) && take(show.wispGlow, "WispGlow", kGlowsEach) && take(show.handRays, "HandRays", kHandRays) &&
			       take(show.swirl, "Swirl", kSwirls) && take(show.motes, "Motes", kMotes);
		}

		void Born(const NiPoint3& a_at, const NiPoint3& a_speed, float a_size, float a_life)
		{
			show.specks[show.next] = { a_at, a_speed, 0.0f, a_life, a_size, Random(0.0f, 100.0f) };
			show.next = (show.next + 1) % show.specks.size();
		}

		NiPoint3 Anywhere() { return { Random(-1.0f, 1.0f), Random(-1.0f, 1.0f), Random(-1.0f, 1.0f) }; }

		void UpdateMotes(float a_delta, const NiPoint3& a_palm)
		{
			const float size = show.scene.size;
			if (show.hand > 0.3f) {
				for (show.handMoteIn -= a_delta; show.handMoteIn <= 0.0f; show.handMoteIn += kMotesEvery) {
					Born(a_palm + Anywhere() * (1.6f * size), (show.scene.palm * Random(2.0f, 7.0f) + Anywhere() * 3.0f) * size, Random(0.25f, 0.6f) * size, Random(0.5f, 1.1f));
				}
			}
			if (show.lit > 0.5f && show.way > 0.9f) {
				for (show.wispMoteIn -= a_delta; show.wispMoteIn <= 0.0f; show.wispMoteIn += kWispMotesEvery) {
					Born(show.wisp + Anywhere() * (0.8f * size), (Anywhere() * 1.5f + NiPoint3{ 0.0f, 0.0f, 1.2f }) * size, Random(0.2f, 0.4f) * size, Random(0.9f, 1.8f));
				}
			}
			for (auto& mote : show.specks) {
				if (mote.life <= 0.0f) {
					continue;
				}
				mote.age += a_delta;
				if (mote.age >= mote.life) {
					mote.life = 0.0f;
					continue;
				}
				const float t = show.time * 1.7f + mote.seed;
				const NiPoint3 stir{ std::sin(t), std::cos(t * 1.3f), 0.8f + 0.4f * std::sin(t * 0.8f) };
				mote.speed += (stir * (3.0f * size) - mote.speed) * (1.0f - std::exp(-1.8f * a_delta));
				mote.at += mote.speed * a_delta;
			}
		}

		void PoseEffects(RE::NiNode* a_stand, float a_delta)
		{
			Hang(show.effects.get(), a_stand);
			const auto     camera = RE::Main::WorldRootCamera();
			const NiPoint3 eye = camera ? camera->world.translate : show.page + show.scene.out * 40.0f;
			const NiPoint3 right = camera ? Column(camera->world.rotate, 2) : NiPoint3{ 1.0f, 0.0f, 0.0f };
			const NiPoint3 up = camera ? Column(camera->world.rotate, 1) : NiPoint3{ 0.0f, 0.0f, 1.0f };
			const float    size = show.scene.size;
			const float    t = show.time;
			const float    breath = 1.0f + 0.07f * std::sin(t * 3.1f) + 0.05f * std::sin(t * 7.3f + 1.0f);
			const float    hand = show.hand;
			const NiPoint3 palm = show.scene.hand + show.scene.palm * (kInPalm * size);
			UpdateMotes(a_delta, palm);

			const auto facing = [&](RE::NiAVObject* a_bone, const NiPoint3& a_at, float a_size, float a_turn = 0.0f) {
				const float c = std::cos(a_turn) * a_size;
				const float n = std::sin(a_turn) * a_size;
				Place(a_bone, a_at, right * c + up * n, up * c - right * n);
			};
			// in the palm: a bright heart in a soft glow, threads of light round it
			facing(show.handGlow.bones[0], palm, (5.0f + 2.5f * hand) * size * breath);
			facing(show.handGlow.bones[1], palm, (13.0f + 9.0f * hand) * size);
			Paint(show.handGlow, Mix(show.look.light, show.look.hot, 0.4f), 0.95f * hand * breath);
			facing(show.swirl.bones[0], palm, (8.5f + 2.0f * hand) * size, t * 1.9f);
			facing(show.swirl.bones[1], palm + (eye - palm) * 0.01f, (6.5f + 1.5f * hand) * size, -t * 2.7f);
			Slide(show.swirl, t * 0.07f, t * -0.05f);
			Paint(show.swirl, show.look.light, 0.9f * hand);

			// out of it, the way the palm looks
			const auto& out = show.scene.palm;
			const auto  aside = Normalized(out.Cross(std::abs(out.z) < 0.9f ? NiPoint3{ 0.0f, 0.0f, 1.0f } : NiPoint3{ 1.0f, 0.0f, 0.0f }));
			const auto  across = out.Cross(aside);
			const auto  root = show.scene.hand + out * (0.8f * size);
			for (std::size_t i = 0; i < show.handRays.bones.size(); ++i) {
				const float k = static_cast<float>(i);
				const float round = k * 1.047f + t * (i % 2 ? 0.5f : -0.4f);
				const float lean = 0.5f + 0.18f * std::sin(t * (1.1f + 0.2f * k) + k * 2.0f);
				const auto  way = Normalized(out * std::cos(lean) + (aside * std::cos(round) + across * std::sin(round)) * std::sin(lean));
				const float tall = (6.5f + 2.5f * std::sin(t * (1.7f + 0.3f * k) + k)) * size * (0.4f + 0.6f * hand);
				Place(show.handRays.bones[i], root, Normalized(way.Cross(eye - root), right) * (2.2f * size), way * tall);
			}
			Paint(show.handRays, show.look.light, 0.55f * hand);

			// the little light over the page
			const float wisp = show.lit * (0.9f + 0.1f * breath);
			facing(show.wispGlow.bones[0], show.wisp, 2.6f * size * breath);
			facing(show.wispGlow.bones[1], show.wisp, 8.0f * size);
			Paint(show.wispGlow, show.look.hot, 0.8f * wisp);

			bool any = false;
			for (std::size_t i = 0; i < show.specks.size(); ++i) {
				const auto& mote = show.specks[i];
				if (mote.life <= 0.0f) {
					Nothing(show.motes.bones[i], palm);
					continue;
				}
				const float at = mote.age / mote.life;
				facing(show.motes.bones[i], mote.at, mote.size * Smooth(mote.age / 0.1f) * (1.0f - Smooth((at - 0.4f) / 0.6f)) * 1.6f);
				any = true;
			}
			Paint(show.motes, show.look.hot, any ? 1.6f : 0.0f);
			Reveal(show.effects.get(), show.page, 120.0f);
		}
	}

	const RE::SpellItem* Known()
	{
		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return nullptr;
		}
		for (const auto id : { kCandlelight, kMagelight }) {
			if (const auto spell = RE::TESForm::LookupByID<RE::SpellItem>(id); spell && player->HasSpell(spell)) {
				return spell;
			}
		}
		for (const auto* spell : player->GetActorRuntimeData().addedSpells) {
			if (IsLightSpell(spell)) {
				return spell;
			}
		}
		const auto base = player->GetActorBase();
		if (const auto* own = base ? base->actorEffects : nullptr; own && own->spells) {
			for (std::uint32_t i = 0; i < own->numSpells; ++i) {
				if (IsLightSpell(own->spells[i])) {
					return own->spells[i];
				}
			}
		}
		return nullptr;
	}

	void Begin(const RE::SpellItem* a_spell)
	{
		const auto* effect = LightOf(a_spell);
		if (!effect && a_spell && !a_spell->effects.empty() && a_spell->effects[0]) {
			effect = a_spell->effects[0]->baseEffect;  // (another mod made it work some other way: its sounds all the same)
		}
		if (!show.on) {
			show = {};
			show.on = true;
			if (!TakeEffects()) {
				logs::error("The light in the hand can't be loaded ({}): is the mod installed whole? The page is only lit", kModel);
				show.effects.reset();
			}
		}
		using Sound = RE::MagicSystem::SoundID;
		show.let = false;
		show.look = LookOf(effect);
		show.handSound = SoundOf(effect, { Sound::kReadyLoop, Sound::kDrawSheatheLPM, Sound::kCharge });
		show.castSound = SoundOf(effect, { Sound::kRelease });
		logs::info("The page is lit with {} ({:08X}), color {:.2f} {:.2f} {:.2f}{}", a_spell ? a_spell->GetName() : "?", a_spell ? a_spell->GetFormID() : 0, show.look.light.red,
			show.look.light.green, show.look.light.blue, show.effects ? "" : ", without the light in the hand");
	}

	void Where(const Scene& a_scene)
	{
		show.scene = a_scene;
		if (!std::exchange(show.placed, true) || show.page.GetDistance(a_scene.page) > kFar) {
			show.page = a_scene.page;
		}
	}

	void Set(float a_hand, float a_lit)
	{
		if (!show.let) {
			show.handTo = Clamp01(a_hand);
			show.litTo = Clamp01(a_lit);
		}
	}

	void Let()
	{
		show.let = true;
		show.handTo = 0.0f;
		show.litTo = 0.0f;
	}

	void Drop()
	{
		if (!show.on) {
			return;
		}
		Silence(150);
		PutOut(show.lamp);
		TakeDown(show.effects.get());
		show = {};
	}

	bool Busy() { return show.on; }

	void Tick(float a_delta, RE::NiNode* a_stand, float a_power)
	{
		if (!show.on) {
			return;
		}
		if (!a_stand || !a_stand->parent || !show.placed) {
			if (show.let) {
				Drop();
			}
			return;
		}
		const float step = std::min(a_delta, 0.05f);
		show.time += step;
		show.hand = std::lerp(show.hand, show.handTo, 1.0f - std::exp(-kHandFollow * step));
		show.lit = std::lerp(show.lit, show.litTo, 1.0f - std::exp(-(show.litTo > show.lit ? kLitIn : kLitOut) * step));
		show.shone = show.shone || show.hand > 0.05f || show.lit > 0.05f;
		show.way = show.litTo <= 0.0f && show.lit < 0.03f ? 0.0f : std::max(show.way, Smooth(show.lit / 0.9f));
		show.page = Lerp(show.page, show.scene.page, 1.0f - std::exp(-kSteady * step));

		const auto&    scene = show.scene;
		const float    t = show.time;
		const NiPoint3 hover = show.page + scene.up * (scene.tall + kWispAbove * scene.size) + scene.out * (kWispAhead * scene.size) +
		                       (NiPoint3{ std::sin(t * 0.9f), std::sin(t * 0.7f + 2.0f), std::sin(t * 1.3f) }) * (0.45f * scene.size);
		const NiPoint3 palm = scene.hand + scene.palm * (kInPalm * scene.size);
		show.wisp = Lerp(palm, hover, show.way);

		if (show.effects) {
			PoseEffects(a_stand, step);
		}
		const float flicker = 1.0f + 0.03f * std::sin(t * 5.3f) + 0.02f * std::sin(t * 9.1f + 2.0f);
		const float much = std::max(kInHandPower * show.hand * (1.0f - show.way), show.lit) * flicker;
		if (show.lamp.light || much > 0.01f) {
			const NiPoint3 over = show.page + scene.out * (kPageAhead * scene.size) + scene.up * (kPageAbove * scene.size);
			if (Light(show.lamp, a_stand, "CrimsonBooksLight", Lerp(palm + scene.palm * scene.size, over, show.way), show.look.light, kLightRadius, kLightPower * a_power * much)) {
				logs::debug("The light is lit");
			}
		}
		UpdateSound();
		const bool dark = (show.let || show.shone) && show.handTo <= 0.0f && show.litTo <= 0.0f && show.hand < 0.01f && show.lit < 0.01f;
		if (dark && std::ranges::none_of(show.specks, [](const Mote& a_mote) { return a_mote.life > 0.0f; })) {
			logs::debug("The light is out");
			Drop();
		}
	}
}
