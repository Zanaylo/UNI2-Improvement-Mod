#include "D3D9/Device11/Device.h"

#include "D3D9/Device11/CommandList.h"
#include "D3D9/Device11/Descriptors.h"
#include "D3D9/Device11/Fence.h"
#include "D3D9/Device11/Footprints.h"
#include "D3D9/Device11/Pipeline.h"
#include "D3D9/Device11/QueryHeap.h"
#include "D3D9/Device11/Queue.h"
#include "D3D9/Device11/Resource.h"
#include "D3D9/Device11/StateTranslation.h"

namespace Device11 {

namespace {

template <typename Made>
HRESULT HandOverIf(HRESULT created, Made* object, REFIID id, void** out)
{
	if (SUCCEEDED(created))
		return HandOver(object, id, out);

	object->Release();
	*out = nullptr;
	return created;
}

}

HRESULT Device::QueryInterface(REFIID id, void** out)
{
	if (out == nullptr || id != __uuidof(IDirectRootSignatures))
		return Object::QueryInterface(id, out);

	AddRef();
	*out = static_cast<IDirectRootSignatures*>(this);
	return S_OK;
}

HRESULT Device::CreateRootSignatureFrom(const D3D12_ROOT_SIGNATURE_DESC& desc, REFIID id, void** out)
{
	RootSignature* const signature = new RootSignature(this);
	return HandOverIf(signature->Create(m_context.device.Get(), desc), signature, id, out);
}

HRESULT Device::CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC*, REFIID id, void** out)
{
	return HandOver(new Queue(this, m_context, m_addresses), id, out);
}

HRESULT Device::CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE, REFIID id, void** out)
{
	return HandOver(new CommandAllocator(this), id, out);
}

HRESULT Device::CreateGraphicsPipelineState(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID id, void** out)
{
	Pipeline* const pipeline = new Pipeline(this);
	return HandOverIf(pipeline->Create(m_context.device.Get(), *desc), pipeline, id, out);
}

HRESULT Device::CreateCommandList(UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator* allocator, ID3D12PipelineState* initial,
	REFIID id, void** out)
{
	CommandList* const list = new CommandList(this);
	return HandOverIf(list->Reset(allocator, initial), list, id, out);
}

HRESULT Device::CheckFeatureSupport(D3D12_FEATURE feature, void* data, UINT bytes)
{
	if (feature == D3D12_FEATURE_FORMAT_SUPPORT && bytes == sizeof(D3D12_FEATURE_DATA_FORMAT_SUPPORT))
	{
		auto& support = *static_cast<D3D12_FEATURE_DATA_FORMAT_SUPPORT*>(data);
		UINT flags = 0;
		const HRESULT result = m_context.device->CheckFormatSupport(support.Format, &flags);
		support.Support1 = static_cast<D3D12_FORMAT_SUPPORT1>(flags);
		support.Support2 = D3D12_FORMAT_SUPPORT2_NONE;
		return result;
	}

	if (feature == D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS && bytes == sizeof(D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS))
	{
		auto& levels = *static_cast<D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS*>(data);
		return m_context.device->CheckMultisampleQualityLevels(levels.Format, levels.SampleCount, &levels.NumQualityLevels);
	}

	return Unsupported("this CheckFeatureSupport question");
}

HRESULT Device::CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC* desc, REFIID id, void** out)
{
	return HandOver(new DescriptorHeap(this, *desc), id, out);
}

UINT Device::GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE)
{
	return sizeof(Descriptor);
}

void Device::CreateShaderResourceView(ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE to)
{
	const UINT levels = desc != nullptr && desc->ViewDimension == D3D12_SRV_DIMENSION_TEXTURE2D ? desc->Texture2D.MipLevels : UINT_MAX;
	DescriptorAt(to)->texture = resource != nullptr ? static_cast<Resource*>(resource)->TextureView(levels) : nullptr;
}

void Device::CreateRenderTargetView(ID3D12Resource* resource, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE to)
{
	DescriptorAt(to)->target = resource != nullptr ? static_cast<Resource*>(resource)->TargetView() : nullptr;
}

void Device::CreateDepthStencilView(ID3D12Resource* resource, const D3D12_DEPTH_STENCIL_VIEW_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE to)
{
	const DXGI_FORMAT format = desc != nullptr ? desc->Format : DXGI_FORMAT_UNKNOWN;
	DescriptorAt(to)->depth = resource != nullptr ? static_cast<Resource*>(resource)->DepthView(format) : nullptr;
}

void Device::CreateSampler(const D3D12_SAMPLER_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE to)
{
	DescriptorAt(to)->sampler = KeepSampler(ToSamplerState(*desc));
}

ID3D11SamplerState* Device::KeepSampler(const D3D11_SAMPLER_DESC& desc)
{
	ComRef<ID3D11SamplerState> made;
	if (FAILED(m_context.device->CreateSamplerState(&desc, made.Out())))
	{
		NoteUnsupported("this sampler");
		return nullptr;
	}

	ID3D11SamplerState* const sampler = made.Get();
	AcquireSRWLockExclusive(&m_samplerLock);
	bool kept = false;
	for (const ComRef<ID3D11SamplerState>& other : m_samplers)
		kept = kept || other.Get() == sampler;

	if (!kept)
		m_samplers.push_back(std::move(made));
	ReleaseSRWLockExclusive(&m_samplerLock);
	return sampler;
}

void Device::CopyDescriptorsSimple(UINT count, D3D12_CPU_DESCRIPTOR_HANDLE to, D3D12_CPU_DESCRIPTOR_HANDLE from, D3D12_DESCRIPTOR_HEAP_TYPE)
{
	for (UINT index = 0; index < count; ++index)
		DescriptorAt(to)[index] = DescriptorAt(from)[index];
}

D3D12_RESOURCE_ALLOCATION_INFO Device::GetResourceAllocationInfo(UINT, UINT, const D3D12_RESOURCE_DESC*)
{
	NoteUnsupported("GetResourceAllocationInfo");
	return {};
}

HRESULT Device::CreateCommittedResource(const D3D12_HEAP_PROPERTIES* heap, D3D12_HEAP_FLAGS, const D3D12_RESOURCE_DESC* desc,
	D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID id, void** out)
{
	Resource* const resource = new Resource(this, m_context, m_addresses);
	const HRESULT result = desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER ? resource->CreateBuffer(*desc, heap->Type)
		: resource->CreateTexture(*desc);
	return HandOverIf(result, resource, id, out);
}

HRESULT Device::WrapTexture(ID3D11Texture2D* texture, ID3D12Resource** resource)
{
	Resource* const wrapped = new Resource(this, m_context, m_addresses);
	return HandOverIf(wrapped->Wrap(texture), wrapped, __uuidof(ID3D12Resource), reinterpret_cast<void**>(resource));
}

HRESULT Device::CreateFence(UINT64 value, D3D12_FENCE_FLAGS, REFIID id, void** out)
{
	Fence* const fence = new Fence(this);
	return HandOverIf(fence->Create(m_context.device.Get(), value), fence, id, out);
}

void Device::GetCopyableFootprints(const D3D12_RESOURCE_DESC* desc, UINT first, UINT count, UINT64 offset,
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT* layouts, UINT* rows, UINT64* rowBytes, UINT64* total)
{
	CopyableFootprints(*desc, first, count, offset, layouts, rows, rowBytes, total);
}

HRESULT Device::CreateQueryHeap(const D3D12_QUERY_HEAP_DESC* desc, REFIID id, void** out)
{
	if (desc->Type != D3D12_QUERY_HEAP_TYPE_TIMESTAMP)
		return Unsupported("a query heap that is not for timestamps");

	QueryHeap* const heap = new QueryHeap(this);
	return HandOverIf(heap->Create(m_context.device.Get(), desc->Count), heap, id, out);
}

LUID Device::GetAdapterLuid()
{
	ComRef<IDXGIDevice> dxgi;
	ComRef<IDXGIAdapter> adapter;
	DXGI_ADAPTER_DESC desc = {};
	if (SUCCEEDED(m_context.device->QueryInterface(__uuidof(IDXGIDevice), dxgi.OutVoid())) &&
		SUCCEEDED(dxgi->GetAdapter(adapter.Out())))
		adapter->GetDesc(&desc);

	return desc.AdapterLuid;
}

}
