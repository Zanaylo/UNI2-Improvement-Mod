#pragma once

#include <Windows.h>

#include <cstdint>
#include <map>

namespace Device11
{
	class Resource;

	class AddressMap
	{
	public:
		void Add(uint64_t address, uint64_t bytes, Resource* resource);
		void Remove(uint64_t address);
		Resource* Find(uint64_t address, uint64_t& offset) const;

	private:
		struct Range
		{
			uint64_t bytes;
			Resource* resource;
		};

		mutable SRWLOCK m_lock = SRWLOCK_INIT;
		std::map<uint64_t, Range> m_ranges;
	};
}
