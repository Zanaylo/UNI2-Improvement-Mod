#pragma once

#include "Core/ComRef.h"
#include "D3D9/Batch2D/RecordClock.h"
#include "D3D9/Batch2D/ScreenToClip.h"
#include "D3D9/Batch2D/UploadBuffer.h"

#include <d3d12.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Batch2D
{
	struct FixedDraw
	{
		ID3D12Resource* target;
		ID3D12Resource* texture;
		D3D12_RENDER_TARGET_BLEND_DESC blend;
		uint8_t blendIndex;
		bool linear;
		bool magnifyLinear;
		bool alphaTest;
		float alphaReference;
		D3D12_VIEWPORT viewport;
		ScreenScale screenScale;
		D3D12_RECT scissor;
		const void* vertices;
		uint32_t vertexBytes;
		uint32_t stride;
		const uint16_t* indices;
		uint32_t indexCount;
	};

	class FixedBatchRenderer
	{
	public:
		static constexpr UINT kMostDraws = 1024;
		// Measured peak across 79k battle ticks is 0.1 MB; keeping 4x1 MB saves 28 MB of 32-bit VA.
		static constexpr uint64_t kUploadBytes = 1u << 20;
		static constexpr uint64_t kRoomPerDraw = 128u << 10;
		static constexpr int kMemorySets = 4;

		bool Create(ID3D12Device* device, char* status, size_t capacity);
		bool SelectMemory(int set);
		bool Record(ID3D12GraphicsCommandList* list, const FixedDraw& draw, char* status, size_t capacity);
		bool IsFull() const { return m_memory->draws >= kMostDraws || m_memory->upload.Left() < kRoomPerDraw; }
		UINT Draws() const { return m_memory->draws; }
		uint64_t UploadUsed() const { return kUploadBytes - m_memory->upload.Left(); }
		void ReleaseUploads();
		void SetClock(IRecordClock& clock) { m_clock = &clock; }

	private:
		struct Memory
		{
			ComRef<ID3D12DescriptorHeap> textureHeap;
			UploadBuffer upload{ kUploadBytes };
			UINT draws = 0;
		};

		bool CreateMemory(Memory& memory);
		bool CreateRootSignature(char* status, size_t capacity);
		bool CompileShaders(char* status, size_t capacity);
		ID3D12PipelineState* Pipeline(const FixedDraw& draw, const D3D12_RESOURCE_DESC& target);
		bool Upload(const FixedDraw& draw, D3D12_VERTEX_BUFFER_VIEW& vertices, D3D12_INDEX_BUFFER_VIEW& indices);
		void BindTexture(ID3D12Resource* texture);

		ID3D12Device* m_device = nullptr;
		IRecordClock* m_clock = &NoClock();
		ComRef<ID3D12RootSignature> m_rootSignature;
		ComRef<ID3DBlob> m_vertexShader;
		ComRef<ID3DBlob> m_pixelShader;
		struct CachedPipeline
		{
			DXGI_FORMAT format;
			UINT sampleCount;
			UINT sampleQuality;
			uint8_t blendIndex;
			D3D12_RENDER_TARGET_BLEND_DESC blend;
			ComRef<ID3D12PipelineState> state;
		};

		std::vector<std::unique_ptr<CachedPipeline>> m_pipelines;
		ComRef<ID3D12DescriptorHeap> m_targetHeap;
		std::unique_ptr<Memory> m_sets[kMemorySets];
		Memory* m_memory = nullptr;
	};
}
