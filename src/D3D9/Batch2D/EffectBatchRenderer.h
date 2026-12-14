#pragma once

#include "Core/ComRef.h"
#include "D3D9/Batch2D/EffectDraw.h"
#include "D3D9/Batch2D/EffectPipelineKey.h"
#include "D3D9/Batch2D/EffectProgram.h"
#include "D3D9/Batch2D/FvfLayout.h"
#include "D3D9/Batch2D/RecordClock.h"
#include "D3D9/Batch2D/SamplerTables.h"
#include "D3D9/Batch2D/ScreenToClip.h"
#include "D3D9/Batch2D/TargetViews.h"
#include "D3D9/Batch2D/UploadBuffer.h"

#include <d3d12.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Batch2D
{
	class EffectBatchRenderer
	{
	public:
		static constexpr UINT kMostDraws = 1024;
		// Measured peak across 79k battle ticks is 9.8 MB; keeping 4x12 MB saves 80 MB of 32-bit VA.
		static constexpr uint64_t kUploadBytes = 12u << 20;
		static constexpr uint64_t kRoomPerDraw = 1u << 20;
		static constexpr int kMemorySets = 4;

		bool Create(ID3D12Device* device, char* status, size_t capacity);
		bool SelectMemory(int set);
		bool Record(ID3D12GraphicsCommandList* list, const EffectDraw& draw, char* status, size_t capacity);
		bool IsFull() const { return m_memory->draws >= kMostDraws || m_memory->upload.Left() < kRoomPerDraw; }
		void ReleaseUploads();
		void ForgetPipelines() { m_pipelines.clear(); }
		void ForgetTargetViews();
		void SetClock(IRecordClock& clock) { m_clock = &clock; }
		uint8_t* LastVertexConstants() const { return m_lastVertexConstants; }
		const uint8_t* LastVertexConstantSource() const { return m_lastVertexSource; }
		size_t LastVertexConstantBytes() const { return m_lastVertexConstantBytes; }
		UINT Draws() const { return m_memory->draws; }
		uint64_t UploadUsed() const { return kUploadBytes - m_memory->upload.Left(); }

	private:
		ID3D12PipelineState* Pipeline(const EffectDraw& draw, const D3D12_RESOURCE_DESC& target, char* status, size_t capacity);
		struct Memory
		{
			ComRef<ID3D12DescriptorHeap> textureHeap;
			ComRef<ID3D12DescriptorHeap> samplerHeap;
			SamplerTables samplers;
			UploadBuffer upload{ kUploadBytes };
			UINT draws = 0;
		};

		bool CreateMemory(Memory& memory);
		bool Upload(const EffectDraw& draw, D3D12_VERTEX_BUFFER_VIEW& vertices, D3D12_INDEX_BUFFER_VIEW& indices,
			D3D12_GPU_VIRTUAL_ADDRESS& vertexConstants, D3D12_GPU_VIRTUAL_ADDRESS& pixelConstants);
		void BindTextures(const EffectDraw& draw);
		int BindSamplers(const EffectDraw& draw);
		void WriteDepthView(const EffectDraw& draw);
		void WriteTargetViews(const EffectDraw& draw, UINT targetCount);

		ID3D12Device* m_device = nullptr;
		IRecordClock* m_clock = &NoClock();
		ComRef<ID3D12RootSignature> m_rootSignature;
		ComRef<ID3D12DescriptorHeap> m_targetHeap;
		ComRef<ID3D12DescriptorHeap> m_depthHeap;
		TargetViews m_views = {};
		ComRef<ID3D12Resource> m_viewsHeld[kMostViewTargets + 1];
		bool m_viewsWritten = false;
		struct CachedPipeline
		{
			EffectPipelineKey key;
			ComRef<ID3D12PipelineState> state;
		};

		std::vector<std::unique_ptr<CachedPipeline>> m_pipelines;
		std::unique_ptr<Memory> m_sets[kMemorySets];
		Memory* m_memory = nullptr;
		uint8_t* m_lastVertexConstants = nullptr;
		const uint8_t* m_lastVertexSource = nullptr;
		size_t m_lastVertexConstantBytes = 0;
		UINT m_srvStep = 0;
		UINT m_samplerStep = 0;
		UINT m_rtvStep = 0;
	};
}
