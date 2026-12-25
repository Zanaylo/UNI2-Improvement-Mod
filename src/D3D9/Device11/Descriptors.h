#pragma once

#include "D3D9/Device11/Child.h"

#include <d3d11_4.h>

#include <vector>

namespace Device11
{
	// Views stay owned by their resource: a reference held here would keep the swap chain's buffer alive and
	// ResizeBuffers refuses to run while one exists.
	struct Descriptor
	{
		ID3D11ShaderResourceView* texture;
		ID3D11RenderTargetView* target;
		ID3D11DepthStencilView* depth;
		ID3D11SamplerState* sampler;
	};

	inline Descriptor* DescriptorAt(D3D12_CPU_DESCRIPTOR_HANDLE handle)
	{
		return reinterpret_cast<Descriptor*>(handle.ptr);
	}

	inline const Descriptor* DescriptorAt(D3D12_GPU_DESCRIPTOR_HANDLE handle)
	{
		return reinterpret_cast<const Descriptor*>(static_cast<uintptr_t>(handle.ptr));
	}

	class DescriptorHeap final : public Child<ID3D12DescriptorHeap>
	{
	public:
		DescriptorHeap(ID3D12Device* device, const D3D12_DESCRIPTOR_HEAP_DESC& desc)
			: Child(device), m_desc(desc), m_descriptors(desc.NumDescriptors)
		{
		}

		D3D12_DESCRIPTOR_HEAP_DESC STDMETHODCALLTYPE GetDesc() override { return m_desc; }

		D3D12_CPU_DESCRIPTOR_HANDLE STDMETHODCALLTYPE GetCPUDescriptorHandleForHeapStart() override
		{
			return { reinterpret_cast<SIZE_T>(m_descriptors.data()) };
		}

		D3D12_GPU_DESCRIPTOR_HANDLE STDMETHODCALLTYPE GetGPUDescriptorHandleForHeapStart() override
		{
			return { reinterpret_cast<uintptr_t>(m_descriptors.data()) };
		}

	private:
		D3D12_DESCRIPTOR_HEAP_DESC m_desc;
		std::vector<Descriptor> m_descriptors;
	};
}
