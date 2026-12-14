#pragma once

#include <cstdint>
#include <unordered_map>

namespace FrameReplay
{
	enum class BufferAction
	{
		Reuse,
		Upload,
		Bypass,
	};

	class BufferResidency
	{
	public:
		BufferResidency(uint32_t mostIdleTicks, uint32_t mostRewrites)
			: m_mostIdleTicks(mostIdleTicks), m_mostRewrites(mostRewrites) {}

		BufferAction Touch(const void* buffer, uint32_t writeCount, bool dynamic, uint32_t tick);
		int TakeIdle(uint32_t tick, const void** idle, int capacity);
		void Erase(const void* buffer) { m_entries.erase(buffer); }
		void Clear() { m_entries.clear(); }

	private:
		struct Entry
		{
			uint32_t writeCount;
			uint32_t lastUse;
			uint32_t rewrites;
			bool volatileContent;
		};

		uint32_t m_mostIdleTicks;
		uint32_t m_mostRewrites;
		std::unordered_map<const void*, Entry> m_entries;
	};
}
