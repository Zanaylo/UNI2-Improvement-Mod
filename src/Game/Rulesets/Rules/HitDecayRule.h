#pragma once

#include <algorithm>
#include <cstdint>

namespace HitDecayRule
{
	constexpr uint32_t kKeepsCorrection = 0x4;
	constexpr int kPercent = 100;
	constexpr int kHitWeight = 10;

	struct Attack
	{
		uint32_t flags;
		int correction;
		bool multiplies;
		int starter;
	};

	inline int Next(int current, const Attack& attack, int hits)
	{
		const int value = current > 0 ? current : kPercent;

		if ((attack.flags & kKeepsCorrection) != 0)
			return value;

		if (hits <= 1 && attack.starter != 0)
			return (std::max)(value * attack.starter / kPercent, 1);

		if (attack.correction == 0)
			return value;

		return (std::max)(attack.multiplies ? value * attack.correction / kPercent :
			(std::min)(value, attack.correction), 1);
	}

	// UNI2 looks the hitstun loss up by a value that starts at 100, and reads 0 as no loss at all.
	inline int ComboValue(int hitWeight)
	{
		return (std::max)(kPercent - hitWeight / kHitWeight, 1);
	}
}
