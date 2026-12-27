#pragma once

#include <cstdint>

namespace OldRepeatHitsRule
{
	constexpr uint32_t kCounterFlag = 0x10;
	constexpr uint32_t kRepeatFlag = 0x4000;

	struct Hit
	{
		uint32_t flags;
		int reaction;
		bool counter;
	};

	struct Reaction
	{
		int onCounter;
		int onRepeat;
	};

	template <typename Finder>
	int ReactionUsed(const Hit& hit, Finder find)
	{
		if (!hit.counter || (hit.flags & kCounterFlag) == 0)
			return hit.reaction;

		const int onCounter = find(hit.reaction).onCounter;

		return onCounter >= 0 ? onCounter : hit.reaction;
	}

	template <typename Finder>
	bool Counts(const Hit& hit, Finder find)
	{
		if ((hit.flags & kRepeatFlag) == 0 || hit.reaction < 0)
			return false;

		return find(ReactionUsed(hit, find)).onRepeat >= 0;
	}
}
