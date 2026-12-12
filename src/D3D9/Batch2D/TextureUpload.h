#pragma once

#include "Core/ComRef.h"

#include <d3d12.h>
#include <d3d9.h>

#include <cstddef>
#include <cstdint>

namespace Batch2D
{
	struct StagingSlice
	{
		ID3D12Resource* buffer = nullptr;
		uint8_t* mapped = nullptr;
		uint64_t offset = 0;
		uint64_t size = 0;
	};

	class TextureUpload
	{
	public:
		bool Record(ID3D12Device* device, ID3D12GraphicsCommandList* list, IDirect3DTexture9* texture, char* status,
			size_t statusSize);
		bool RecordInto(ID3D12Device* device, ID3D12GraphicsCommandList* list, IDirect3DTexture9* texture,
			ID3D12Resource* existing, const StagingSlice* staging, uint64_t* usedBytes, char* status,
			size_t statusSize);
		static uint64_t MeasureBytes(ID3D12Device* device, IDirect3DTexture9* texture, D3D12_RESOURCE_DESC* outDesc = nullptr);
		ID3D12Resource* Texture() const { return m_texture.Get(); }
		bool UsedTransientStaging() const { return static_cast<bool>(m_upload); }

	private:
		bool CreateResources(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, UINT64 uploadBytes,
			ID3D12Resource* existing, const StagingSlice* staging);
		bool Fill(IDirect3DTexture9* texture, uint8_t* mapped, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT* footprints,
			const UINT* rows, const UINT64* rowBytes, UINT levels);

		ComRef<ID3D12Resource> m_texture;
		ComRef<ID3D12Resource> m_upload;
	};
}
