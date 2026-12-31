#pragma once

#include <cstdint>

namespace MeterGainRule
{
	constexpr uint32_t kPaidOnSwing = 0x1000000;
	constexpr int kPercent = 100;

	// A move that already paid part of its meter when it came out only pays the rest when it connects.
	inline int AttackerPercent(uint32_t attackFlags, int swingPercent)
	{
		return (attackFlags & kPaidOnSwing) != 0 ? kPercent - swingPercent : kPercent;
	}
}
