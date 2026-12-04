#pragma once

namespace PaletteRoom
{
	int PickLongestIdle(const bool* occupied, const int* lastBound, int count, int now, int inUseFrames);
}
