#pragma once

#include <cstdint>

namespace Batch2D
{
	class UploadArena
	{
	public:
		explicit UploadArena(uint64_t capacity) : m_capacity(capacity) {}

		bool Reserve(uint64_t bytes, uint64_t alignment, uint64_t& offset);
		void Reset() { m_used = 0; }
		uint64_t Used() const { return m_used; }
		uint64_t Left() const { return m_capacity - m_used; }

	private:
		uint64_t m_capacity;
		uint64_t m_used = 0;
	};
}
