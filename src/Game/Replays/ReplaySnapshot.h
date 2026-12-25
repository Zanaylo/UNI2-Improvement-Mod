#pragma once

#include <cstdint>

struct ReplaySnapshot
{
	static constexpr int kCursors = 16;

	int32_t frame;
	int32_t size;
	uint8_t* data;
	uint8_t* dataEnd;
	uint8_t* dataCapacity;
	int32_t cursors[kCursors];
};

static_assert(sizeof(void*) != 4 || sizeof(ReplaySnapshot) == 0x54, "the game reads this layout");
