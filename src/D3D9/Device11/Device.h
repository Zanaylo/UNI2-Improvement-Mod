#pragma once

#include "D3D9/Device11/AddressMap.h"
#include "D3D9/Device11/Child.h"
#include "D3D9/Device11/Context.h"
#include "D3D9/Device11/RootSignature.h"

#include <utility>
#include <vector>


namespace Device11
{
	class Device final : public Object<ID3D12Device>, public IDirectRootSignatures
	{
	public:
		explicit Device(Context&& context) : m_context(std::move(context)) {}

		Context& Native() { return m_context; }
		HRESULT WrapTexture(ID3D11Texture2D* texture, ID3D12Resource** resource);

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override;
		ULONG STDMETHODCALLTYPE AddRef() override { return Object::AddRef(); }
		ULONG STDMETHODCALLTYPE Release() override { return Object::Release(); }

		HRESULT STDMETHODCALLTYPE CreateRootSignatureFrom(const D3D12_ROOT_SIGNATURE_DESC& desc, REFIID id, void** out) override;

		UINT STDMETHODCALLTYPE GetNodeCount() override { return 1; }
		HRESULT STDMETHODCALLTYPE CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC* desc, REFIID id, void** out) override;
		HRESULT STDMETHODCALLTYPE CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE type, REFIID id, void** out) override;
		HRESULT STDMETHODCALLTYPE CreateGraphicsPipelineState(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID id, void** out) override;
		HRESULT STDMETHODCALLTYPE CreateComputePipelineState(const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**) override { return Unsupported("CreateComputePipelineState"); }
		HRESULT STDMETHODCALLTYPE CreateCommandList(UINT node, D3D12_COMMAND_LIST_TYPE type, ID3D12CommandAllocator* allocator, ID3D12PipelineState* initial, REFIID id, void** out) override;
		HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D12_FEATURE feature, void* data, UINT bytes) override;
		HRESULT STDMETHODCALLTYPE CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC* desc, REFIID id, void** out) override;
		UINT STDMETHODCALLTYPE GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE type) override;
		HRESULT STDMETHODCALLTYPE CreateRootSignature(UINT, const void*, SIZE_T, REFIID, void**) override { return Unsupported("a serialized root signature"); }
		void STDMETHODCALLTYPE CreateConstantBufferView(const D3D12_CONSTANT_BUFFER_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override { NoteUnsupported("CreateConstantBufferView"); }
		void STDMETHODCALLTYPE CreateShaderResourceView(ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE to) override;
		void STDMETHODCALLTYPE CreateUnorderedAccessView(ID3D12Resource*, ID3D12Resource*, const D3D12_UNORDERED_ACCESS_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override { NoteUnsupported("CreateUnorderedAccessView"); }
		void STDMETHODCALLTYPE CreateRenderTargetView(ID3D12Resource* resource, const D3D12_RENDER_TARGET_VIEW_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE to) override;
		void STDMETHODCALLTYPE CreateDepthStencilView(ID3D12Resource* resource, const D3D12_DEPTH_STENCIL_VIEW_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE to) override;
		void STDMETHODCALLTYPE CreateSampler(const D3D12_SAMPLER_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE to) override;
		void STDMETHODCALLTYPE CopyDescriptors(UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, D3D12_DESCRIPTOR_HEAP_TYPE) override { NoteUnsupported("CopyDescriptors"); }
		void STDMETHODCALLTYPE CopyDescriptorsSimple(UINT count, D3D12_CPU_DESCRIPTOR_HANDLE to, D3D12_CPU_DESCRIPTOR_HANDLE from, D3D12_DESCRIPTOR_HEAP_TYPE type) override;
		D3D12_RESOURCE_ALLOCATION_INFO STDMETHODCALLTYPE GetResourceAllocationInfo(UINT, UINT, const D3D12_RESOURCE_DESC*) override;
		D3D12_HEAP_PROPERTIES STDMETHODCALLTYPE GetCustomHeapProperties(UINT, D3D12_HEAP_TYPE type) override { return { type }; }
		HRESULT STDMETHODCALLTYPE CreateCommittedResource(const D3D12_HEAP_PROPERTIES* heap, D3D12_HEAP_FLAGS flags, const D3D12_RESOURCE_DESC* desc, D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE* clear, REFIID id, void** out) override;
		HRESULT STDMETHODCALLTYPE CreateHeap(const D3D12_HEAP_DESC*, REFIID, void**) override { return Unsupported("CreateHeap"); }
		HRESULT STDMETHODCALLTYPE CreatePlacedResource(ID3D12Heap*, UINT64, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**) override { return Unsupported("CreatePlacedResource"); }
		HRESULT STDMETHODCALLTYPE CreateReservedResource(const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**) override { return Unsupported("CreateReservedResource"); }
		HRESULT STDMETHODCALLTYPE CreateSharedHandle(ID3D12DeviceChild*, const SECURITY_ATTRIBUTES*, DWORD, LPCWSTR, HANDLE*) override { return Unsupported("CreateSharedHandle"); }
		HRESULT STDMETHODCALLTYPE OpenSharedHandle(HANDLE, REFIID, void**) override { return Unsupported("OpenSharedHandle"); }
		HRESULT STDMETHODCALLTYPE OpenSharedHandleByName(LPCWSTR, DWORD, HANDLE*) override { return Unsupported("OpenSharedHandleByName"); }
		HRESULT STDMETHODCALLTYPE MakeResident(UINT, ID3D12Pageable* const*) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE Evict(UINT, ID3D12Pageable* const*) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE CreateFence(UINT64 value, D3D12_FENCE_FLAGS flags, REFIID id, void** out) override;
		HRESULT STDMETHODCALLTYPE GetDeviceRemovedReason() override { return m_context.device->GetDeviceRemovedReason(); }
		void STDMETHODCALLTYPE GetCopyableFootprints(const D3D12_RESOURCE_DESC* desc, UINT first, UINT count, UINT64 offset, D3D12_PLACED_SUBRESOURCE_FOOTPRINT* layouts, UINT* rows, UINT64* rowBytes, UINT64* total) override;
		HRESULT STDMETHODCALLTYPE CreateQueryHeap(const D3D12_QUERY_HEAP_DESC* desc, REFIID id, void** out) override;
		HRESULT STDMETHODCALLTYPE SetStablePowerState(BOOL) override { return Unsupported("SetStablePowerState"); }
		HRESULT STDMETHODCALLTYPE CreateCommandSignature(const D3D12_COMMAND_SIGNATURE_DESC*, ID3D12RootSignature*, REFIID, void**) override { return Unsupported("CreateCommandSignature"); }
		void STDMETHODCALLTYPE GetResourceTiling(ID3D12Resource*, UINT*, D3D12_PACKED_MIP_INFO*, D3D12_TILE_SHAPE*, UINT*, UINT, D3D12_SUBRESOURCE_TILING*) override { NoteUnsupported("GetResourceTiling"); }
		LUID STDMETHODCALLTYPE GetAdapterLuid() override;

	private:
		// The runtime hands back the same sampler object for equal descriptions, so keeping one of each is bounded by its 4096 limit.
		ID3D11SamplerState* KeepSampler(const D3D11_SAMPLER_DESC& desc);

		Context m_context;
		AddressMap m_addresses;
		SRWLOCK m_samplerLock = SRWLOCK_INIT;
		std::vector<ComRef<ID3D11SamplerState>> m_samplers;
	};
}
