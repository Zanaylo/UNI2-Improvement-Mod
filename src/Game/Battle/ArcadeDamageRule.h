#pragma once

#include <cstdint>

namespace ArcadeDamageRule
{
	constexpr uint32_t kTimed = 0x1;
	constexpr uint32_t kChip = 0x2;
	constexpr int kHitSteps = 32;
	constexpr int kPercent = 100;

	struct Hit
	{
		uint32_t flags;
		int hitsBefore;
		int comboFrames;
	};

	struct TimeStep
	{
		int lastFrame;
		int percent;
	};

	constexpr TimeStep kTimeSteps[] = { { 180, 100 }, { 240, 85 }, { 300, 65 }, { 360, 55 } };
	constexpr int kLastPercent = 40;

	inline int TimePercent(int comboFrames)
	{
		for (const TimeStep& step : kTimeSteps)
		{
			if (comboFrames <= step.lastFrame)
				return step.percent;
		}

		return kLastPercent;
	}

	inline int Scale(int damage, const Hit& hit)
	{
		if ((hit.flags & kChip) != 0)
			return damage;

		const int left = kHitSteps - hit.hitsBefore;
		const int scaled = damage * (left < 1 ? 1 : left) / kHitSteps;

		return (hit.flags & kTimed) != 0 ? scaled * TimePercent(hit.comboFrames) / kPercent : scaled;
	}
}
