#pragma once

#include "Core/ComRef.h"
#include "D3D9/Batch2D/UploadBuffer.h"
#include "D3D9/Overlay12/OverlayTypes.h"

#include <d3d12.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Overlay12
{
	class OverlayRenderer
	{
	public:
		static constexpr int kMemorySets = 3;
		static constexpr UINT kMostTexturesPerFrame = 2048;
		static constexpr uint64_t kUploadBytes = 2u << 20;

		bool Create(ID3D12Device* device, char* status, size_t capacity);
		void Release();
		bool IsCreated() const { return m_device != nullptr; }

		void BeginSlot(int slot);
		bool UploadTexture(ID3D12GraphicsCommandList* list, int slot, const TextureUploadData& upload);
		bool UpdateTextureRect(ID3D12GraphicsCommandList* list, int slot, const TextureSubUpload& update);
		void RetireTexture(int slot, uint64_t id);
		bool Record(ID3D12GraphicsCommandList* list, ID3D12Resource* target, int slot, const OverlaySnapshot& snapshot);

		size_t TextureCount() const { return m_textures.size(); }

	private:
		struct Memory
		{
			ComRef<ID3D12DescriptorHeap> srvHeap;
			Batch2D::UploadBuffer upload{ kUploadBytes };
			std::vector<ComRef<ID3D12Resource>> retired;
			std::unordered_map<uint64_t, UINT> boundSlot;
			UINT nextDescriptor = 0;
		};

		bool CreateRootSignature(char* status, size_t capacity);
		bool CreatePipelines(char* status, size_t capacity);
		bool CreateMemory(Memory& memory);
		bool EnsureWhiteTexture(ID3D12GraphicsCommandList* list, int slot);
		D3D12_GPU_DESCRIPTOR_HANDLE BindTexture(Memory& memory, uint64_t textureId);

		ID3D12Device* m_device = nullptr;
		ComRef<ID3D12RootSignature> m_rootSignature;
		ComRef<ID3D12DescriptorHeap> m_rtvHeap;
		ComRef<ID3D12PipelineState> m_pipelines[static_cast<size_t>(OverlayBlend::Count)];
		ComRef<ID3D12Resource> m_whiteTexture;
		std::unique_ptr<Memory> m_sets[kMemorySets];
		std::unordered_map<uint64_t, ComRef<ID3D12Resource>> m_textures;
		UINT m_srvStep = 0;
	};
}
