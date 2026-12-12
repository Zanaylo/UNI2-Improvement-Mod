#include "D3D9/Batch2D/TechniqueTable.h"

#include <cstring>

namespace Batch2D {

TechniqueTable::TechniqueTable(const char* noneName, NameFn name) : m_name(name)
{
	strcpy_s(m_entries[kNone].name, noneName);
}

uint16_t TechniqueTable::IndexOf(const void* effect, const void* technique)
{
	if (effect == nullptr)
		return kNone;

	for (int index = 1; index < m_count; ++index)
	{
		if (m_entries[index].effect == effect && m_entries[index].technique == technique)
			return static_cast<uint16_t>(index);
	}

	if (m_count >= kMostTechniques)
		return kNone;

	Entry& entry = m_entries[m_count];
	entry = { effect, technique, {} };
	if (!m_name(effect, technique, entry.name, sizeof(entry.name)))
		strcpy_s(entry.name, "unnamed");

	return static_cast<uint16_t>(m_count++);
}

const char* TechniqueTable::NameOf(uint16_t index) const
{
	return index < m_count ? m_entries[index].name : m_entries[kNone].name;
}

}
