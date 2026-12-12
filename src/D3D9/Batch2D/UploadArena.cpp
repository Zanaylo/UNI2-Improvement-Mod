#include "D3D9/Batch2D/UploadArena.h"

namespace Batch2D {

bool UploadArena::Reserve(uint64_t bytes, uint64_t alignment, uint64_t& offset)
{
	const uint64_t start = (m_used + alignment - 1) / alignment * alignment;
	if (start > m_capacity || bytes > m_capacity - start)
		return false;

	offset = start;
	m_used = start + bytes;
	return true;
}

}
