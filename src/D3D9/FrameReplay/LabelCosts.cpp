#include "D3D9/FrameReplay/LabelCosts.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace FrameReplay {

namespace {

constexpr const char* kOther = "other";

}

LabelCost& LabelCosts::Find(const char* label)
{
	for (int index = 0; index < m_count; ++index)
	{
		if (strcmp(m_costs[index].label, label) == 0)
			return m_costs[index];
	}

	const bool lastSlot = m_count == kMostLabels - 1;
	if (m_count == kMostLabels)
		return Find(kOther);

	LabelCost& added = m_costs[m_count++];
	added = {};
	sprintf_s(added.label, "%s", lastSlot ? kOther : label);
	return added;
}

void LabelCosts::Add(const char* label, double milliseconds)
{
	LabelCost& cost = Find(label);
	cost.milliseconds += milliseconds;
	++cost.draws;
}

void LabelCosts::SortByCost()
{
	std::sort(m_costs, m_costs + m_count, [](const LabelCost& a, const LabelCost& b) { return a.milliseconds > b.milliseconds; });
}

}
