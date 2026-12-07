#pragma once

#include <Windows.h>

#include <cstdint>
#include <string>

namespace AddressSpace
{
	struct Summary
	{
		uint64_t freeBytes;
		uint64_t largestFree;
		uint64_t reservedBytes;
		uint64_t imageCommitted;
		uint64_t privateCommitted;
		uint64_t mappedCommitted;
	};

	void Add(Summary& summary, const MEMORY_BASIC_INFORMATION& region);
	std::string Describe(const Summary& summary);

	Summary Walk();
}
