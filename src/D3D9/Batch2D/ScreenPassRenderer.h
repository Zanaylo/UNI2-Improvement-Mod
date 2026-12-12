#pragma once

#include "Core/ComRef.h"

#include <d3d12.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Batch2D
{
	struct ScreenPassDraw
	{
		static constexpr UINT kTextures = 4;
		static constexpr UINT kConstants = 12;

		ID3D12Resource* target;
		D3D12_SHADER_BYTECODE pixelShader;
		ID3D12Resource* textures[kTextures];
		bool linearFirst;
		float constants[kConstants];
		uint64_t shaderKey = 0;
	};

	class ScreenPassRenderer
	{
	public:
		static constexpr UINT kMostPasses = 32;
		static constexpr int kMemorySets = 4;

		bool Create(ID3D12Device* device, char* status, size_t capacity);
		bool SelectMemory(int set);
		bool IsFull() const { return m_memory != nullptr && m_memory->passes >= kMostPasses; }
		void ReleaseUploads();
		void ForgetPipelines() { m_pipelines.clear(); }
		bool Record(ID3D12GraphicsCommandList* list, const ScreenPassDraw& draw, char* status, size_t capacity);

	private:
		struct Memory
		{
			ComRef<ID3D12DescriptorHeap> textureHeap;
			UINT passes = 0;
		};

		struct CachedPipeline
		{
			uint64_t shaderKey;
			DXGI_FORMAT format;
			UINT sampleCount;
			UINT sampleQuality;
			bool linearFirst;
			ComRef<ID3D12PipelineState> state;
		};

		bool CreateRootSignature(bool linearFirst, char* status, size_t capacity);
		ID3D12RootSignature* RootSignature(bool linearFirst) const;
		ID3D12PipelineState* Pipeline(const ScreenPassDraw& draw, const D3D12_RESOURCE_DESC& target);
		D3D12_GPU_DESCRIPTOR_HANDLE BindTextures(const ScreenPassDraw& draw);

		ID3D12Device* m_device = nullptr;
		ComRef<ID3D12RootSignature> m_pointFirst;
		ComRef<ID3D12RootSignature> m_linearFirst;
		ComRef<ID3D12DescriptorHeap> m_targetHeap;
		std::vector<std::unique_ptr<CachedPipeline>> m_pipelines;
		std::unique_ptr<Memory> m_sets[kMemorySets];
		Memory* m_memory = nullptr;
	};
}
