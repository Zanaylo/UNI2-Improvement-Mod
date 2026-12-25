#pragma once

#include <d3d12.h>

namespace Device11
{
	struct FormatBlock
	{
		UINT bytes;
		UINT side;
	};

	FormatBlock BlockOf(DXGI_FORMAT format);
	UINT LevelSide(UINT64 side, UINT level);
	void CopyableFootprints(const D3D12_RESOURCE_DESC& desc, UINT first, UINT count, UINT64 baseOffset,
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT* layouts, UINT* rows, UINT64* rowBytes, UINT64* totalBytes);
}
