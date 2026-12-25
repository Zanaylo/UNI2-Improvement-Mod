#include "D3D9/Device11/Footprints.h"

#include <cstdint>

namespace Device11 {

namespace {

constexpr UINT kBlockSide = 4;

UINT64 AlignUp(UINT64 value, UINT64 alignment)
{
	return (value + alignment - 1) / alignment * alignment;
}

}

FormatBlock BlockOf(DXGI_FORMAT format)
{
	switch (format)
	{
	case DXGI_FORMAT_R8_UNORM:
	case DXGI_FORMAT_A8_UNORM:
		return { 1, 1 };
	case DXGI_FORMAT_B4G4R4A4_UNORM:
	case DXGI_FORMAT_B5G6R5_UNORM:
	case DXGI_FORMAT_B5G5R5A1_UNORM:
	case DXGI_FORMAT_R16_FLOAT:
		return { 2, 1 };
	case DXGI_FORMAT_B8G8R8A8_UNORM:
	case DXGI_FORMAT_B8G8R8X8_UNORM:
	case DXGI_FORMAT_R8G8B8A8_UNORM:
	case DXGI_FORMAT_R10G10B10A2_UNORM:
	case DXGI_FORMAT_R32_FLOAT:
		return { 4, 1 };
	case DXGI_FORMAT_R16G16B16A16_UNORM:
	case DXGI_FORMAT_R16G16B16A16_FLOAT:
		return { 8, 1 };
	case DXGI_FORMAT_R32G32B32A32_FLOAT:
		return { 16, 1 };
	case DXGI_FORMAT_BC1_UNORM:
		return { 8, kBlockSide };
	case DXGI_FORMAT_BC2_UNORM:
	case DXGI_FORMAT_BC3_UNORM:
		return { 16, kBlockSide };
	default:
		return { 0, 0 };
	}
}

UINT LevelSide(UINT64 side, UINT level)
{
	const UINT64 shrunk = side >> level;
	return shrunk > 0 ? static_cast<UINT>(shrunk) : 1u;
}

void CopyableFootprints(const D3D12_RESOURCE_DESC& desc, UINT first, UINT count, UINT64 baseOffset,
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT* layouts, UINT* rows, UINT64* rowBytes, UINT64* totalBytes)
{
	const FormatBlock block = BlockOf(desc.Format);
	if (block.bytes == 0)
	{
		if (totalBytes != nullptr)
			*totalBytes = UINT64_MAX;
		return;
	}

	UINT64 end = 0;
	for (UINT index = 0; index < count; ++index)
	{
		const UINT width = static_cast<UINT>(AlignUp(LevelSide(desc.Width, first + index), block.side));
		const UINT height = static_cast<UINT>(AlignUp(LevelSide(desc.Height, first + index), block.side));
		const UINT blockRows = height / block.side;
		const UINT64 bytes = static_cast<UINT64>(width / block.side) * block.bytes;
		const UINT64 pitch = AlignUp(bytes, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
		const UINT64 offset = AlignUp(end, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
		end = offset + pitch * (blockRows - 1) + bytes;

		if (layouts != nullptr)
			layouts[index] = { baseOffset + offset, { desc.Format, width, height, 1, static_cast<UINT>(pitch) } };
		if (rows != nullptr)
			rows[index] = blockRows;
		if (rowBytes != nullptr)
			rowBytes[index] = bytes;
	}

	if (totalBytes != nullptr)
		*totalBytes = end;
}

}
