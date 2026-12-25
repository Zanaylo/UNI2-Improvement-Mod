#include "D3D9/Device11/AddressMap.h"

namespace Device11 {

void AddressMap::Add(uint64_t address, uint64_t bytes, Resource* resource)
{
	AcquireSRWLockExclusive(&m_lock);
	m_ranges[address] = { bytes, resource };
	ReleaseSRWLockExclusive(&m_lock);
}

void AddressMap::Remove(uint64_t address)
{
	AcquireSRWLockExclusive(&m_lock);
	m_ranges.erase(address);
	ReleaseSRWLockExclusive(&m_lock);
}

Resource* AddressMap::Find(uint64_t address, uint64_t& offset) const
{
	Resource* found = nullptr;
	AcquireSRWLockShared(&m_lock);
	auto range = m_ranges.upper_bound(address);
	if (range != m_ranges.begin())
	{
		--range;
		if (address - range->first < range->second.bytes)
		{
			found = range->second.resource;
			offset = address - range->first;
		}
	}
	ReleaseSRWLockShared(&m_lock);
	return found;
}

}
