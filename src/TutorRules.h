#pragma once

#include <algorithm>
#include <string_view>

// What Spell Tutor's script (st_SpellTutorScript, version 1.2) asks before a tome may be studied and how long that takes, worked out
// before the book is taken out. Whether the spell is learned then is left to the script itself. (No game types: tested on its own.)
namespace TutorRules
{
	struct Ways
	{
		bool  needsPerk{ false };
		float perkFor[5]{};  // (0: not for spells of this level)
		bool  needsSkill{ false };
		float skillFor[5]{};
		bool  needsMagicka{ false };

		float timeBase{ 0.0f };  // minutes
		float timeLevel{ 0.0f };
		float timePerk{ 0.0f };  // percent
		float timeSkill{ 0.0f };
		float timeLeast{ 0.0f };
	};

	struct Student
	{
		int   level{ 0 };  // the spell's: 0, 25, 50, 75, 100
		float skill{ 0.0f };
		bool  perk{ false };
		float magicka{ 0.0f };
		int   cost{ 0 };
	};

	// novice 0 .. master 4
	constexpr int Grade(int a_level) { return std::clamp(a_level / 25, 0, 4); }

	constexpr const char* Lacks(const Ways& a_ways, const Student& a_student)
	{
		const int grade = Grade(a_student.level);
		if (a_ways.needsPerk && a_ways.perkFor[grade] != 0.0f && !a_student.perk) {
			return "the perk is missing";
		}
		if (a_ways.needsSkill && a_student.skill < static_cast<float>(static_cast<int>(a_ways.skillFor[grade]))) {
			return "the skill is too low";
		}
		if (a_ways.needsMagicka && a_student.magicka < static_cast<float>(a_student.cost)) {
			return "not enough magicka";
		}
		return nullptr;
	}

	// in the game's time
	constexpr float Hours(const Ways& a_ways, const Student& a_student)
	{
		const float whole = (a_ways.timeBase + a_ways.timeLevel * static_cast<float>(1 + a_student.level / 25)) / 60.0f;
		const float faster = 1.0f + (a_student.perk ? a_ways.timePerk * 0.01f : 0.0f) + a_student.skill * a_ways.timeSkill * 0.01f;
		return std::max(faster > 0.0f ? whole / faster : whole, a_ways.timeLeast / 60.0f);
	}

	// Learned bit by bit, the script keeps how much that is in the tome's name: "Spell Tome: Fireball # 45%". 0..1
	constexpr float Progress(std::string_view a_name)
	{
		const auto percent = a_name.rfind('%');
		if (percent == std::string_view::npos) {
			return 0.0f;
		}
		int value = 0;
		int digit = 1;
		for (auto at = percent; at-- > 0 && digit <= 100 && a_name[at] >= '0' && a_name[at] <= '9'; digit *= 10) {
			value += (a_name[at] - '0') * digit;
		}
		return static_cast<float>(std::min(value, 100)) / 100.0f;
	}
}
