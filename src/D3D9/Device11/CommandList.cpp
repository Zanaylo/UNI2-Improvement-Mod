#include "D3D9/Device11/CommandList.h"

#include "D3D9/Device11/Descriptors.h"
#include "D3D9/Device11/Pipeline.h"
#include "D3D9/Device11/QueryHeap.h"
#include "D3D9/Device11/Resource.h"
#include "D3D9/Device11/RootSignature.h"

#include <algorithm>

namespace Device11 {

HRESULT CommandList::QueryInterface(REFIID id, void** out)
{
	if (out == nullptr || id != __uuidof(ID3D12CommandList))
		return Child::QueryInterface(id, out);

	AddRef();
	*out = static_cast<ID3D12CommandList*>(this);
	return S_OK;
}

HRESULT CommandList::Close()
{
	return S_OK;
}

HRESULT CommandList::Reset(ID3D12CommandAllocator*, ID3D12PipelineState* initial)
{
	m_commands.clear();
	m_words.clear();
	m_areas.clear();
	if (initial != nullptr)
		SetPipelineState(initial);

	return S_OK;
}

Command& CommandList::Add(CommandKind kind)
{
	m_commands.emplace_back();
	m_commands.back().kind = kind;
	return m_commands.back();
}

UINT CommandList::KeepAreas(UINT count, const D3D12_RECT* areas)
{
	const UINT first = static_cast<UINT>(m_areas.size());
	m_areas.insert(m_areas.end(), areas, areas + count);
	return first;
}

void CommandList::DrawInstanced(UINT count, UINT instances, UINT first, UINT firstInstance)
{
	Add(CommandKind::Draw).draw = { count, instances, first, 0, firstInstance };
}

void CommandList::DrawIndexedInstanced(UINT count, UINT instances, UINT first, INT baseVertex, UINT firstInstance)
{
	Add(CommandKind::DrawIndexed).draw = { count, instances, first, baseVertex, firstInstance };
}

void CommandList::CopyTextureRegion(const D3D12_TEXTURE_COPY_LOCATION* to, UINT x, UINT y, UINT z,
	const D3D12_TEXTURE_COPY_LOCATION* from, const D3D12_BOX* box)
{
	Resource* const target = static_cast<Resource*>(to->pResource);
	Resource* const source = static_cast<Resource*>(from->pResource);
	const bool toTexture = to->Type == D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	const bool fromTexture = from->Type == D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	if (toTexture == fromTexture || z != 0 || box != nullptr)
	{
		NoteUnsupported("this kind of CopyTextureRegion");
		return;
	}

	if (toTexture)
		Add(CommandKind::Upload).upload = { target, source, to->SubresourceIndex, x, y, from->PlacedFootprint };
	else
		Add(CommandKind::Readback).readback = { target, source, from->SubresourceIndex, to->PlacedFootprint };
}

void CommandList::CopyResource(ID3D12Resource* to, ID3D12Resource* from)
{
	Add(CommandKind::CopyResource).copy = { static_cast<Resource*>(to), static_cast<Resource*>(from) };
}

void CommandList::ResolveSubresource(ID3D12Resource* to, UINT toLevel, ID3D12Resource* from, UINT fromLevel, DXGI_FORMAT format)
{
	Add(CommandKind::Resolve).resolve = { static_cast<Resource*>(to), static_cast<Resource*>(from), toLevel, fromLevel, format };
}

void CommandList::IASetPrimitiveTopology(D3D12_PRIMITIVE_TOPOLOGY topology)
{
	Add(CommandKind::Topology).topology = topology;
}

void CommandList::RSSetViewports(UINT count, const D3D12_VIEWPORT* viewports)
{
	if (count != 1)
	{
		NoteUnsupported("more than one viewport");
		return;
	}

	Add(CommandKind::Viewport).viewport = *viewports;
}

void CommandList::RSSetScissorRects(UINT count, const D3D12_RECT* areas)
{
	if (count != 1)
	{
		NoteUnsupported("more than one scissor rectangle");
		return;
	}

	Add(CommandKind::Scissor).scissor = *areas;
}

void CommandList::OMSetBlendFactor(const FLOAT factor[4])
{
	Command& command = Add(CommandKind::BlendFactor);
	for (int channel = 0; channel < 4; ++channel)
		command.blendFactor[channel] = factor != nullptr ? factor[channel] : 1.0f;
}

void CommandList::OMSetStencilRef(UINT reference)
{
	Add(CommandKind::StencilRef).stencilRef = reference;
}

void CommandList::SetPipelineState(ID3D12PipelineState* pipeline)
{
	Add(CommandKind::Pipeline).pipeline = static_cast<Pipeline*>(pipeline);
}

void CommandList::SetGraphicsRootSignature(ID3D12RootSignature* layout)
{
	Add(CommandKind::RootLayout).layout = static_cast<RootSignature*>(layout);
}

void CommandList::SetGraphicsRootDescriptorTable(UINT parameter, D3D12_GPU_DESCRIPTOR_HANDLE table)
{
	Add(CommandKind::RootTable).table = { parameter, table };
}

void CommandList::SetGraphicsRoot32BitConstant(UINT parameter, UINT value, UINT offset)
{
	SetGraphicsRoot32BitConstants(parameter, 1, &value, offset);
}

void CommandList::SetGraphicsRoot32BitConstants(UINT parameter, UINT count, const void* values, UINT offset)
{
	const UINT first = static_cast<UINT>(m_words.size());
	const uint32_t* const words = static_cast<const uint32_t*>(values);
	m_words.insert(m_words.end(), words, words + count);
	Add(CommandKind::RootConstants).constants = { parameter, first, count, offset };
}

void CommandList::SetGraphicsRootConstantBufferView(UINT parameter, D3D12_GPU_VIRTUAL_ADDRESS address)
{
	Add(CommandKind::RootBuffer).buffer = { parameter, address };
}

void CommandList::IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* view)
{
	Add(CommandKind::IndexBuffer).indices = view != nullptr ? *view : D3D12_INDEX_BUFFER_VIEW{};
}

void CommandList::IASetVertexBuffers(UINT first, UINT count, const D3D12_VERTEX_BUFFER_VIEW* views)
{
	if (first + count > kMostVertexBuffers)
	{
		NoteUnsupported("this many vertex buffers");
		return;
	}

	for (UINT index = 0; index < count; ++index)
		Add(CommandKind::VertexBuffer).vertices = { first + index, views != nullptr ? views[index] : D3D12_VERTEX_BUFFER_VIEW{} };
}

void CommandList::OMSetRenderTargets(UINT count, const D3D12_CPU_DESCRIPTOR_HANDLE* targets, BOOL contiguous,
	const D3D12_CPU_DESCRIPTOR_HANDLE* depth)
{
	TargetArgs args = {};
	args.count = (std::min)(count, kMostTargets);
	for (UINT index = 0; index < args.count; ++index)
		args.targets[index] = contiguous ? DescriptorAt(targets[0])[index].target : DescriptorAt(targets[index])->target;

	args.depth = depth != nullptr ? DescriptorAt(*depth)->depth : nullptr;
	Add(CommandKind::Targets).targets = args;
}

void CommandList::ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE target, D3D12_CLEAR_FLAGS flags, FLOAT depth, UINT8 stencil,
	UINT count, const D3D12_RECT* areas)
{
	const UINT kept = areas != nullptr && count > 0 ? count : kEveryArea;
	const UINT first = kept != kEveryArea ? KeepAreas(count, areas) : 0;
	Add(CommandKind::ClearDepth).clearDepth = { DescriptorAt(target)->depth, static_cast<UINT>(flags), depth, stencil, first, kept };
}

void CommandList::ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE target, const FLOAT colour[4], UINT count, const D3D12_RECT* areas)
{
	const UINT kept = areas != nullptr && count > 0 ? count : kEveryArea;
	const UINT first = kept != kEveryArea ? KeepAreas(count, areas) : 0;
	Add(CommandKind::ClearColour).clearColour = { DescriptorAt(target)->target, { colour[0], colour[1], colour[2], colour[3] }, first, kept };
}

void CommandList::EndQuery(ID3D12QueryHeap* heap, D3D12_QUERY_TYPE type, UINT index)
{
	if (type != D3D12_QUERY_TYPE_TIMESTAMP)
	{
		NoteUnsupported("a query that is not a timestamp");
		return;
	}

	Add(CommandKind::Stamp).stamp = { static_cast<QueryHeap*>(heap), index };
}

void CommandList::ResolveQueryData(ID3D12QueryHeap* heap, D3D12_QUERY_TYPE, UINT first, UINT count, ID3D12Resource* to, UINT64 offset)
{
	Add(CommandKind::ReadStamps).readStamps = { static_cast<QueryHeap*>(heap), first, count, static_cast<Resource*>(to), offset };
}

}
