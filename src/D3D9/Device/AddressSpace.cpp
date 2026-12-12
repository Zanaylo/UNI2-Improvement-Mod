#include "D3D9/Device/AddressSpace.h"

#include <cstdio>

namespace {

constexpr uint64_t kMegabyte = 1024 * 1024;

unsigned long long Megabytes(uint64_t bytes)
{
	return static_cast<unsigned long long>(bytes / kMegabyte);
}

void AddCommitted(AddressSpace::Summary& summary, const MEMORY_BASIC_INFORMATION& region)
{
	const uint64_t size = region.RegionSize;

	if (region.Type == MEM_IMAGE)
		summary.imageCommitted += size;
	else if (region.Type == MEM_MAPPED)
		summary.mappedCommitted += size;
	else
		summary.privateCommitted += size;
}

}

void AddressSpace::Add(Summary& summary, const MEMORY_BASIC_INFORMATION& region)
{
	const uint64_t size = region.RegionSize;

	if (region.State == MEM_FREE)
	{
		summary.freeBytes += size;

		if (size > summary.largestFree)
			summary.largestFree = size;

		return;
	}

	if (region.State == MEM_RESERVE)
	{
		summary.reservedBytes += size;
		return;
	}

	AddCommitted(summary, region);
}

std::string AddressSpace::Describe(const Summary& summary)
{
	char text[192] = {};
	sprintf_s(text, "address space: free %llu MB (largest block %llu MB), reserved %llu MB, committed image %llu MB, "
		"private %llu MB, mapped %llu MB", Megabytes(summary.freeBytes), Megabytes(summary.largestFree),
		Megabytes(summary.reservedBytes), Megabytes(summary.imageCommitted), Megabytes(summary.privateCommitted),
		Megabytes(summary.mappedCommitted));

	return text;
}

AddressSpace::Summary AddressSpace::Walk()
{
	SYSTEM_INFO system = {};
	GetSystemInfo(&system);

	Summary summary = {};
	auto address = static_cast<const uint8_t*>(system.lpMinimumApplicationAddress);
	const auto last = static_cast<const uint8_t*>(system.lpMaximumApplicationAddress);

	MEMORY_BASIC_INFORMATION region = {};

	while (address < last && VirtualQuery(address, &region, sizeof(region)) == sizeof(region))
	{
		Add(summary, region);
		const uintptr_t next = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
		if (region.RegionSize == 0 || next <= reinterpret_cast<uintptr_t>(address))
			break;
		address = reinterpret_cast<const uint8_t*>(next);
	}

	return summary;
}
