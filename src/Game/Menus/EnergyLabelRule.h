#pragma once

#include <cstdint>

namespace EnergyLabelRule
{
	struct Place
	{
		int8_t left;
		int32_t right;

		bool operator==(const Place& other) const { return left == other.left && right == other.right; }
	};

	constexpr Place kStock = { 0x52, 0x490 };

	constexpr int kOldFrameShift = 8;
	constexpr Place kOldFrame = { kStock.left - kOldFrameShift, kStock.right + kOldFrameShift };

	inline Place Wanted(bool oldFrame)
	{
		return oldFrame ? kOldFrame : kStock;
	}

	inline bool IsKnown(const Place& place)
	{
		return place == kStock || place == kOldFrame;
	}
}
