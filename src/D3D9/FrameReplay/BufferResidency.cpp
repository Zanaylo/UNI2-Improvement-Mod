#include "D3D9/FrameReplay/BufferResidency.h"

namespace FrameReplay
{

BufferAction BufferResidency::Touch(const void* buffer, uint32_t writeCount, bool dynamic, uint32_t tick)
{
	if (dynamic)
		return BufferAction::Bypass;

	const auto found = m_entries.find(buffer);
	if (found == m_entries.end())
	{
		m_entries.emplace(buffer, Entry{ writeCount, tick, 0, false });
		return BufferAction::Upload;
	}

	Entry& entry = found->second;
	entry.lastUse = tick;
	if (entry.volatileContent)
		return BufferAction::Bypass;

	if (entry.writeCount == writeCount)
		return BufferAction::Reuse;

	entry.writeCount = writeCount;
	entry.volatileContent = ++entry.rewrites > m_mostRewrites;
	return entry.volatileContent ? BufferAction::Bypass : BufferAction::Upload;
}

int BufferResidency::TakeIdle(uint32_t tick, const void** idle, int capacity)
{
	int count = 0;
	for (auto entry = m_entries.begin(); entry != m_entries.end() && count < capacity;)
	{
		if (tick - entry->second.lastUse < m_mostIdleTicks)
		{
			++entry;
			continue;
		}

		idle[count++] = entry->first;
		entry = m_entries.erase(entry);
	}

	return count;
}

}
