#pragma once

#include <cstdint>
#include <unordered_map>

namespace FrameReplay
{
	class TextureAges
	{
	public:
		explicit TextureAges(uint32_t mostIdleTicks) : m_mostIdleTicks(mostIdleTicks) {}

		bool NeedsUpload(const void* texture) const;
		void Uploaded(const void* texture, uint32_t tick);
		void Used(const void* texture, uint32_t tick);
		void Written(const void* texture);
		int TakeIdle(uint32_t tick, const void** idle, int capacity);
		void Erase(const void* texture) { m_entries.erase(texture); }
		int Count() const { return static_cast<int>(m_entries.size()); }
		void Clear() { m_entries.clear(); }

	private:
		struct Entry
		{
			uint32_t lastUse;
			bool written;
		};

		uint32_t m_mostIdleTicks;
		std::unordered_map<const void*, Entry> m_entries;
	};
}
