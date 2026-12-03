#include "Hooks/BaseRelocations.h"

#include <Windows.h>

#include <algorithm>
#include <cstring>

namespace {

constexpr uint16_t kHighLow = IMAGE_REL_BASED_HIGHLOW;
constexpr uint16_t kOffsetMask = 0x0fff;
constexpr size_t kBlockHeader = sizeof(IMAGE_BASE_RELOCATION);

uint32_t Read32(const uint8_t* data, size_t at)
{
	uint32_t value = 0;
	memcpy(&value, data + at, sizeof(value));

	return value;
}

uint16_t Read16(const uint8_t* data, size_t at)
{
	uint16_t value = 0;
	memcpy(&value, data + at, sizeof(value));

	return value;
}

bool IsReadableRange(uintptr_t address, size_t size)
{
	constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
		PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

	uintptr_t current = address;
	const uintptr_t stop = address + size;

	while (current < stop)
	{
		MEMORY_BASIC_INFORMATION info = {};

		if (VirtualQuery(reinterpret_cast<const void*>(current), &info, sizeof(info)) != sizeof(info))
			return false;

		if (info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 ||
			(info.Protect & kReadable) == 0)
		{
			return false;
		}

		const uintptr_t next = reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;

		if (next <= current)
			return false;

		current = next;
	}

	return true;
}

}

bool BaseRelocations::Parse(const uint8_t* directory, size_t directorySize, uint32_t rangeRva, size_t rangeSize,
	std::vector<size_t>& outOffsets)
{
	outOffsets.clear();

	if (directory == nullptr || directorySize < kBlockHeader || rangeSize < sizeof(uint32_t))
		return false;

	const uint64_t rangeStart = rangeRva;
	const uint64_t rangeEnd = rangeStart + rangeSize;
	size_t at = 0;

	while (at + kBlockHeader <= directorySize)
	{
		const uint32_t pageRva = Read32(directory, at);
		const uint32_t blockSize = Read32(directory, at + sizeof(uint32_t));

		if (blockSize < kBlockHeader || blockSize > directorySize - at)
			break;

		const size_t entries = (blockSize - kBlockHeader) / sizeof(uint16_t);

		for (size_t i = 0; i < entries; ++i)
		{
			const uint16_t entry = Read16(directory, at + kBlockHeader + i * sizeof(uint16_t));

			if ((entry >> 12) != kHighLow)
				continue;

			const uint64_t rva = static_cast<uint64_t>(pageRva) + (entry & kOffsetMask);

			if (rva < rangeStart || rva + sizeof(uint32_t) > rangeEnd)
				continue;

			outOffsets.push_back(static_cast<size_t>(rva - rangeStart));
		}

		at += blockSize;
	}

	std::sort(outOffsets.begin(), outOffsets.end());
	outOffsets.erase(std::unique(outOffsets.begin(), outOffsets.end()), outOffsets.end());

	return !outOffsets.empty();
}

bool BaseRelocations::InRange(uintptr_t imageBase, size_t imageSize, uintptr_t rangeStart, size_t rangeSize,
	std::vector<size_t>& outOffsets)
{
	outOffsets.clear();

	if (imageBase == 0 || imageSize < sizeof(IMAGE_DOS_HEADER) || rangeStart < imageBase ||
		rangeSize < sizeof(uint32_t))
	{
		return false;
	}

	const uintptr_t rangeRva = rangeStart - imageBase;

	if (rangeRva > imageSize || rangeSize > imageSize - rangeRva)
		return false;

	const IMAGE_DOS_HEADER* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase);

	if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0)
		return false;

	const size_t ntOffset = static_cast<size_t>(dos->e_lfanew);

	if (ntOffset > imageSize || sizeof(IMAGE_NT_HEADERS32) > imageSize - ntOffset)
		return false;

	const IMAGE_NT_HEADERS32* const nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(imageBase + ntOffset);

	if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
		nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_BASERELOC)
	{
		return false;
	}

	const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];

	if (dir.VirtualAddress == 0 || dir.Size < kBlockHeader || dir.VirtualAddress > imageSize ||
		dir.Size > imageSize - dir.VirtualAddress)
	{
		return false;
	}

	const uintptr_t dirAddress = imageBase + dir.VirtualAddress;

	if (!IsReadableRange(dirAddress, dir.Size))
		return false;

	return Parse(reinterpret_cast<const uint8_t*>(dirAddress), dir.Size, static_cast<uint32_t>(rangeRva),
		rangeSize, outOffsets);
}
