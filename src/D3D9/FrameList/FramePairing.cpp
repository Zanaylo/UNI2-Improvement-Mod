#include "D3D9/FrameList/FramePairing.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace FrameList {

bool FramePairing::Add(uint64_t key, bool owned, Kind kind, float x, float y)
{
	int& count = m_counts[m_current];

	if (count >= kMostItems)
	{
		++m_dropped;
		return false;
	}

	m_ticks[m_current][count] = { key, static_cast<uint32_t>(count), x, y, kind, owned, false, false, {} };
	++count;
	return true;
}

TickCounts FramePairing::Close(IMotionSink* motions)
{
	Sort(m_ticks[m_current], m_counts[m_current]);

	TickCounts counts = {};
	counts.dropped = m_dropped;
	Pair(counts, motions);

	m_current ^= 1;
	m_counts[m_current] = 0;
	m_dropped = 0;
	return counts;
}

void FramePairing::Reset()
{
	m_counts[0] = 0;
	m_counts[1] = 0;
	m_current = 0;
	m_dropped = 0;
}

void FramePairing::Sort(Item* items, int count)
{
	std::sort(items, items + count, [](const Item& a, const Item& b) {
		return a.key != b.key ? a.key < b.key : a.order < b.order;
	});
}

int FramePairing::RunEnd(const Item* items, int start, int count, uint64_t key)
{
	int end = start;

	while (end < count && items[end].key == key)
		++end;

	return end;
}

void FramePairing::Pair(TickCounts& counts, IMotionSink* motions)
{
	Item* const current = m_ticks[m_current];
	Item* const previous = m_ticks[m_current ^ 1];
	const int currentCount = m_counts[m_current];
	const int previousCount = m_counts[m_current ^ 1];

	int p = 0;
	int c = 0;
	while (c < currentCount)
	{
		const uint64_t key = current[c].key;
		const int currentEnd = RunEnd(current, c, currentCount, key);

		while (p < previousCount && previous[p].key < key)
			++p;

		const int previousEnd = RunEnd(previous, p, previousCount, key);
		PairRun(current + c, currentEnd - c, previous + p, previousEnd - p, counts, motions);

		c = currentEnd;
		p = previousEnd;
	}
}

void FramePairing::Follow(Item& item, const Item& before, IMotionSink* motions)
{
	if (before.hasPrevious && motions != nullptr)
		motions->OnMotion({ item.kind, before.previous, { before.x, before.y }, { item.x, item.y } });

	item.previous = { before.x, before.y };
	item.hasPrevious = true;
}

void FramePairing::PairRun(Item* current, int currentCount, Item* previous, int previousCount, TickCounts& counts,
	IMotionSink* motions)
{
	for (int c = 0; c < currentCount; ++c)
	{
		Item& item = current[c];
		KindCounts& kind = counts.kinds[item.kind];
		++kind.items;
		kind.owned += item.owned ? 1 : 0;

		Item* nearest = nullptr;
		float nearestDistance = FLT_MAX;
		for (int p = 0; p < previousCount; ++p)
		{
			const float distance = std::fabs(item.x - previous[p].x) + std::fabs(item.y - previous[p].y);
			if (previous[p].taken || distance >= nearestDistance)
				continue;

			nearest = &previous[p];
			nearestDistance = distance;
		}

		if (nearest == nullptr)
			continue;

		nearest->taken = true;
		Follow(item, *nearest, motions);
		++kind.paired;
		const bool moved = std::fabs(item.x - nearest->x) > kJumpDistance || std::fabs(item.y - nearest->y) > kJumpDistance;
		kind.jumps += moved ? 1 : 0;
	}
}

}
