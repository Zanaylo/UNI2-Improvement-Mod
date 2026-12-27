#pragma once

#include <cstring>

namespace OldSoundNumbersRule
{
	constexpr const char* kSharedSounds = "normal_se";

	struct Moved
	{
		int was;
		int now;
	};

	constexpr Moved kMoved[] = {
		{ 37, 16 },
	};

	inline int Now(bool olderGame, const char* group, int index)
	{
		if (!olderGame || group == nullptr || strcmp(group, kSharedSounds) != 0)
			return index;

		for (const Moved& moved : kMoved)
		{
			if (moved.was == index)
				return moved.now;
		}

		return index;
	}
}
