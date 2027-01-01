#include "PageGlint.h"

#include "BookLight.h"
#include "Shine.h"

#include <random>

namespace PageGlint
{
	using namespace Shine;

	namespace
	{
		using Color = RE::NiColor;

		constexpr const char* kModel = "CrimsonBooks\\Light.nif";
		constexpr const char* kSound = "UISkillsGlowSD";  // (the stars of the skills, when one is looked at)
		constexpr float       kVolume = 0.55f;

		constexpr float kPasses = 1.7f;  // seconds from side to side
		constexpr float kLasts = 3.3f;   // the last spark is out
		constexpr float kLetGo = 0.25f;
		constexpr float kLift = 3.4f;    // off the paper (units; a thick book's pages rise that much beside its spine)
		constexpr float kSlant = 0.32f;
		constexpr float kSparkEvery = 0.05f;
		constexpr float kLampRadius = 110.0f;
		constexpr float kLampPower = 0.6f;

		struct Spark
		{
			NiPoint3 at;  // (from the middle: aside, up, out)
			NiPoint3 speed;
			float    age{ 0.0f };
			float    life{ 0.0f };  // 0: none
			float    size{ 0.0f };
		};

		struct Show
		{
			bool                                 on{ false };
			bool                                 let{ false };
			bool                                 placed{ false };
			Scene                                scene;
			RE::NiPointer<RE::NiNode>            effects;
			EffectShape                          band;
			EffectShape                          veil;
			EffectShape                          sparks;
			std::array<Spark, BookLight::kMotes> specks;
			std::size_t                          next{ 0 };
			float                                sparkIn{ 0.0f };
			Lamp                                 lamp;
			float                                time{ 0.0f };
			float                                left{ 1.0f };
		};
		Show             show;
		auto&            original = *new RE::NiPointer<RE::NiNode>;  // (never freed: the game is gone before us)
		std::minstd_rand dice{ 20270102 };

		Color Gold() { return { 1.0f, 0.74f, 0.3f }; }
		Color Pale() { return { 1.0f, 0.9f, 0.62f }; }

		float Random(float a_from, float a_to) { return std::uniform_real_distribution<float>(a_from, a_to)(dice); }

		bool TakeEffects()
		{
			show.effects = CopyOf(kModel, original);
			const auto take = [](EffectShape& a_out, const char* a_name, int a_bones) { return TakeEffect(show.effects.get(), original.get(), a_out, a_name, a_bones); };
			EffectShape rays;
			EffectShape swirl;
			if (!show.effects || !take(show.band, "HandGlow", BookLight::kGlowsEach) || !take(show.veil, "WispGlow", BookLight::kGlowsEach) ||
				!take(show.sparks, "Motes", BookLight::kMotes) || !take(rays, "HandRays", BookLight::kHandRays) || !take(swirl, "Swirl", BookLight::kSwirls)) {
				return false;
			}
			Paint(rays, Gold(), 0.0f);  // (not needed here)
			Paint(swirl, Gold(), 0.0f);
			return true;
		}

		// where the band is, from one side (-1) to the other (1), and how bright
		float BandAt(float a_time) { return std::lerp(-1.0f, 1.0f, Smooth(a_time / kPasses)); }
		float BandMuch(float a_time) { return Smooth(a_time / 0.35f) * (1.0f - Smooth((a_time - (kPasses - 0.5f)) / 0.5f)); }

		void UpdateSparks(float a_delta)
		{
			const auto& scene = show.scene;
			if (BandMuch(show.time) > 0.3f) {
				for (show.sparkIn -= a_delta; show.sparkIn <= 0.0f; show.sparkIn += kSparkEvery) {
					const float high = Random(-0.9f, 0.9f) * scene.tall;
					const float side = (BandAt(show.time) * 0.85f + Random(-0.06f, 0.06f)) * scene.wide;
					show.specks[show.next] = { { side + high * kSlant, high, kLift * 0.5f }, { Random(-1.0f, 1.5f), Random(0.5f, 3.0f), Random(1.5f, 4.5f) }, 0.0f, Random(0.7f, 1.4f),
						Random(0.25f, 0.6f) };
					show.next = (show.next + 1) % show.specks.size();
				}
			}
			for (auto& spark : show.specks) {
				if (spark.life <= 0.0f) {
					continue;
				}
				spark.age += a_delta;
				if (spark.age >= spark.life) {
					spark.life = 0.0f;
					continue;
				}
				spark.at += spark.speed * a_delta;
				spark.speed = spark.speed * std::exp(-1.2f * a_delta);
			}
		}

		void PoseEffects(RE::NiNode* a_stand, const NiPoint3& a_aside, float a_much)
		{
			Hang(show.effects.get(), a_stand);
			const auto&    scene = show.scene;
			const float    s = scene.size;
			const float    much = a_much * show.left;
			const NiPoint3 over = scene.middle + scene.out * (kLift * s);
			const NiPoint3 at = over + a_aside * (BandAt(show.time) * scene.wide * 0.85f);
			// a slanting band over the whole height, soft at its ends
			const auto along = Normalized(scene.up + a_aside * kSlant);
			const auto across = Normalized(along.Cross(scene.out));
			const auto part = along * (scene.tall * 0.36f);
			Place(show.band.bones[0], at + part, across * (6.5f * s), along * (scene.tall * 1.6f));
			Place(show.band.bones[1], at - part, across * (6.5f * s), along * (scene.tall * 1.6f));
			Paint(show.band, Pale(), 0.42f * much);
			// and the page warm with it
			Place(show.veil.bones[0], over, a_aside * (scene.wide * 2.6f), scene.up * (scene.tall * 2.8f));
			Place(show.veil.bones[1], at, across * (17.0f * s), along * (scene.tall * 2.7f));
			Paint(show.veil, Gold(), 0.26f * much);

			const auto     camera = RE::Main::WorldRootCamera();
			const NiPoint3 right = camera ? Column(camera->world.rotate, 2) : a_aside;
			const NiPoint3 up = camera ? Column(camera->world.rotate, 1) : scene.up;
			bool           any = false;
			for (std::size_t i = 0; i < show.specks.size(); ++i) {
				const auto& spark = show.specks[i];
				if (spark.life <= 0.0f) {
					Nothing(show.sparks.bones[i], over);
					continue;
				}
				const float size = spark.size * 1.6f * s * Smooth(spark.age / 0.1f) * (1.0f - Smooth((spark.age / spark.life - 0.4f) / 0.6f));
				Place(show.sparks.bones[i], scene.middle + a_aside * spark.at.x + scene.up * spark.at.y + scene.out * (spark.at.z * s), right * size, up * size);
				any = true;
			}
			Paint(show.sparks, Pale(), any ? 1.5f * show.left : 0.0f);
			Reveal(show.effects.get(), scene.middle, 120.0f);
		}
	}

	void Begin()
	{
		Drop();
		show.on = true;
		if (!TakeEffects()) {
			logs::error("The shimmer over the page can't be loaded ({}): is the mod installed whole? The page is only lit", kModel);
			show.effects.reset();
		}
		logs::debug("A golden shimmer over the page");
	}

	void Where(const Scene& a_scene)
	{
		show.scene = a_scene;
		if (!std::exchange(show.placed, true)) {
			RE::BSSoundHandle sound;
			Play(sound, nullptr, kSound, kVolume, show.scene.middle);
		}
	}

	void Let() { show.let = true; }

	void Drop()
	{
		PutOut(show.lamp);
		TakeDown(show.effects.get());
		show = {};
	}

	bool Busy() { return show.on; }

	void Tick(float a_delta, RE::NiNode* a_stand)
	{
		if (!show.on) {
			return;
		}
		const float step = std::min(a_delta, 0.05f);
		show.left = show.let ? std::max(show.left - step / kLetGo, 0.0f) : show.left;
		show.time += step;
		if (show.left <= 0.0f || show.time >= kLasts) {
			Drop();
			return;
		}
		if (!a_stand || !a_stand->parent || !show.placed) {
			return;
		}
		const auto&    scene = show.scene;
		const NiPoint3 aside = Normalized(scene.up.Cross(scene.out));
		const float    much = BandMuch(show.time);
		if (show.effects) {
			UpdateSparks(step);
			PoseEffects(a_stand, aside, much);
		}
		const NiPoint3 over = scene.middle + aside * (BandAt(show.time) * scene.wide * 0.6f) + scene.out * (9.0f * scene.size);
		Light(show.lamp, a_stand, "CrimsonBooksGlint", over, Gold(), kLampRadius, kLampPower * much * show.left);
	}
}
