#include "D3D9/Batch2D/SamplerTables.h"

#include <cstring>

namespace Batch2D {

int SamplerTables::Find(const D3D12_SAMPLER_DESC (&samplers)[kSlots], bool& added)
{
	added = false;
	for (size_t index = 0; index < m_tables.size(); ++index)
	{
		if (memcmp(m_tables[index].data(), samplers, sizeof(samplers)) == 0)
			return static_cast<int>(index);
	}

	if (Count() >= kMostTables)
		return kFull;

	Table table = {};
	memcpy(table.data(), samplers, sizeof(samplers));
	m_tables.push_back(table);
	added = true;
	return Count() - 1;
}

}
