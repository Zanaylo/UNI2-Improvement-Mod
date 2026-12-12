#include "D3D9/FrameReplay/TextureAges.h"

namespace FrameReplay {

bool TextureAges::NeedsUpload(const void* texture) const
{
	const auto found = m_entries.find(texture);
	return found == m_entries.end() || found->second.written;
}

void TextureAges::Uploaded(const void* texture, uint32_t tick)
{
	m_entries[texture] = { tick, false };
}

void TextureAges::Used(const void* texture, uint32_t tick)
{
	const auto found = m_entries.find(texture);
	if (found != m_entries.end())
		found->second.lastUse = tick;
}

void TextureAges::Written(const void* texture)
{
	const auto found = m_entries.find(texture);
	if (found != m_entries.end())
		found->second.written = true;
}

int TextureAges::TakeIdle(uint32_t tick, const void** idle, int capacity)
{
	int taken = 0;
	for (auto entry = m_entries.begin(); entry != m_entries.end() && taken < capacity;)
	{
		if (tick - entry->second.lastUse <= m_mostIdleTicks)
		{
			++entry;
			continue;
		}

		idle[taken++] = entry->first;
		entry = m_entries.erase(entry);
	}

	return taken;
}

}
