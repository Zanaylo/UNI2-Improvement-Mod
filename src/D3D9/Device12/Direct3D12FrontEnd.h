#pragma once

#include <d3d9.h>

struct ID3D12Device;

namespace Device12
{
	IDirect3D9* CreateFrontEnd(ID3D12Device* d3d12Device);
	bool OwnsVTableEntry(const void* address);
	UINT PopulatedMipLevels(IDirect3DTexture9* texture);
}
