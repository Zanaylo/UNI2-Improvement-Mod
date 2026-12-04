#include "Palette/PaletteRoom.h"

int PaletteRoom::PickLongestIdle(const bool* occupied, const int* lastBound, int count, int now, int inUseFrames)
{
	int picked = -1;

	for (int i = 0; i < count; ++i)
	{
		if (!occupied[i] || now - lastBound[i] <= inUseFrames)
			continue;

		if (picked < 0 || lastBound[i] < lastBound[picked])
			picked = i;
	}

	return picked;
}
