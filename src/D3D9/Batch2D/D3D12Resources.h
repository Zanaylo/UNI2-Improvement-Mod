#pragma once

#include "Core/ComRef.h"

#include <d3d12.h>

namespace Batch2D
{
	D3D12_RESOURCE_DESC BufferDesc(UINT64 bytes);
	HRESULT CreateBuffer(ID3D12Device* device, D3D12_HEAP_TYPE heap, UINT64 bytes, D3D12_RESOURCE_STATES state,
		ComRef<ID3D12Resource>& buffer);
	HRESULT CreateTexture(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state,
		ComRef<ID3D12Resource>& texture);
	HRESULT CreateRootSignature(ID3D12Device* device, const D3D12_ROOT_SIGNATURE_DESC& desc,
		ComRef<ID3D12RootSignature>& signature);
}
