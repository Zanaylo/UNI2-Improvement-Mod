#pragma once

#include "D3D9/Device11/Child.h"

#include <cstdint>
#include <vector>

struct ID3D11DepthStencilView;
struct ID3D11RenderTargetView;

namespace Device11
{
	class Pipeline;
	class QueryHeap;
	class Resource;
	class RootSignature;

	constexpr UINT kMostTargets = D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT;
	constexpr UINT kMostVertexBuffers = 4;
	constexpr UINT kEveryArea = UINT_MAX;

	enum class CommandKind : uint8_t
	{
		CopyResource,
		Upload,
		Readback,
		Resolve,
		ClearColour,
		ClearDepth,
		RootLayout,
		RootTable,
		RootBuffer,
		RootConstants,
		Pipeline,
		Targets,
		Viewport,
		Scissor,
		Topology,
		VertexBuffer,
		IndexBuffer,
		BlendFactor,
		StencilRef,
		Draw,
		DrawIndexed,
		Stamp,
		ReadStamps
	};

	struct CopyArgs { Resource* to; Resource* from; };
	struct UploadArgs { Resource* to; Resource* from; UINT level; UINT x; UINT y; D3D12_PLACED_SUBRESOURCE_FOOTPRINT shape; };
	struct ReadbackArgs { Resource* to; Resource* from; UINT level; D3D12_PLACED_SUBRESOURCE_FOOTPRINT shape; };
	struct ResolveArgs { Resource* to; Resource* from; UINT toLevel; UINT fromLevel; DXGI_FORMAT format; };
	struct ClearColourArgs { ID3D11RenderTargetView* target; float colour[4]; UINT firstArea; UINT areas; };
	struct ClearDepthArgs { ID3D11DepthStencilView* target; UINT flags; float depth; UINT8 stencil; UINT firstArea; UINT areas; };
	struct TableArgs { UINT parameter; D3D12_GPU_DESCRIPTOR_HANDLE table; };
	struct BufferArgs { UINT parameter; D3D12_GPU_VIRTUAL_ADDRESS address; };
	struct ConstantArgs { UINT parameter; UINT firstWord; UINT words; UINT offset; };
	struct TargetArgs { UINT count; ID3D11RenderTargetView* targets[kMostTargets]; ID3D11DepthStencilView* depth; };
	struct VertexArgs { UINT slot; D3D12_VERTEX_BUFFER_VIEW view; };
	struct DrawArgs { UINT count; UINT instances; UINT first; INT baseVertex; UINT firstInstance; };
	struct StampArgs { QueryHeap* heap; UINT index; };
	struct ReadStampArgs { QueryHeap* heap; UINT first; UINT count; Resource* to; UINT64 offset; };

	struct Command
	{
		CommandKind kind;
		union
		{
			CopyArgs copy;
			UploadArgs upload;
			ReadbackArgs readback;
			ResolveArgs resolve;
			ClearColourArgs clearColour;
			ClearDepthArgs clearDepth;
			RootSignature* layout;
			TableArgs table;
			BufferArgs buffer;
			ConstantArgs constants;
			Pipeline* pipeline;
			TargetArgs targets;
			D3D12_VIEWPORT viewport;
			D3D12_RECT scissor;
			D3D12_PRIMITIVE_TOPOLOGY topology;
			VertexArgs vertices;
			D3D12_INDEX_BUFFER_VIEW indices;
			float blendFactor[4];
			UINT stencilRef;
			DrawArgs draw;
			StampArgs stamp;
			ReadStampArgs readStamps;
		};
	};

	class CommandAllocator final : public Child<ID3D12CommandAllocator>
	{
	public:
		explicit CommandAllocator(ID3D12Device* device) : Child(device) {}
		HRESULT STDMETHODCALLTYPE Reset() override { return S_OK; }
	};

	class CommandList final : public Child<ID3D12GraphicsCommandList>
	{
	public:
		explicit CommandList(ID3D12Device* device) : Child(device) {}

		const std::vector<Command>& Commands() const { return m_commands; }
		const uint32_t* Words(UINT first) const { return m_words.data() + first; }
		const D3D12_RECT* Areas(UINT first) const { return m_areas.data() + first; }

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override;
		D3D12_COMMAND_LIST_TYPE STDMETHODCALLTYPE GetType() override { return D3D12_COMMAND_LIST_TYPE_DIRECT; }
		HRESULT STDMETHODCALLTYPE Close() override;
		HRESULT STDMETHODCALLTYPE Reset(ID3D12CommandAllocator* allocator, ID3D12PipelineState* initial) override;
		void STDMETHODCALLTYPE ClearState(ID3D12PipelineState*) override { NoteUnsupported("ClearState"); }
		void STDMETHODCALLTYPE DrawInstanced(UINT count, UINT instances, UINT first, UINT firstInstance) override;
		void STDMETHODCALLTYPE DrawIndexedInstanced(UINT count, UINT instances, UINT first, INT baseVertex, UINT firstInstance) override;
		void STDMETHODCALLTYPE Dispatch(UINT, UINT, UINT) override { NoteUnsupported("Dispatch"); }
		void STDMETHODCALLTYPE CopyBufferRegion(ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT64) override { NoteUnsupported("CopyBufferRegion"); }
		void STDMETHODCALLTYPE CopyTextureRegion(const D3D12_TEXTURE_COPY_LOCATION* to, UINT x, UINT y, UINT z, const D3D12_TEXTURE_COPY_LOCATION* from, const D3D12_BOX* box) override;
		void STDMETHODCALLTYPE CopyResource(ID3D12Resource* to, ID3D12Resource* from) override;
		void STDMETHODCALLTYPE CopyTiles(ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Resource*, UINT64, D3D12_TILE_COPY_FLAGS) override { NoteUnsupported("CopyTiles"); }
		void STDMETHODCALLTYPE ResolveSubresource(ID3D12Resource* to, UINT toLevel, ID3D12Resource* from, UINT fromLevel, DXGI_FORMAT format) override;
		void STDMETHODCALLTYPE IASetPrimitiveTopology(D3D12_PRIMITIVE_TOPOLOGY topology) override;
		void STDMETHODCALLTYPE RSSetViewports(UINT count, const D3D12_VIEWPORT* viewports) override;
		void STDMETHODCALLTYPE RSSetScissorRects(UINT count, const D3D12_RECT* areas) override;
		void STDMETHODCALLTYPE OMSetBlendFactor(const FLOAT factor[4]) override;
		void STDMETHODCALLTYPE OMSetStencilRef(UINT reference) override;
		void STDMETHODCALLTYPE SetPipelineState(ID3D12PipelineState* pipeline) override;
		void STDMETHODCALLTYPE ResourceBarrier(UINT, const D3D12_RESOURCE_BARRIER*) override {}
		void STDMETHODCALLTYPE ExecuteBundle(ID3D12GraphicsCommandList*) override { NoteUnsupported("ExecuteBundle"); }
		void STDMETHODCALLTYPE SetDescriptorHeaps(UINT, ID3D12DescriptorHeap* const*) override {}
		void STDMETHODCALLTYPE SetComputeRootSignature(ID3D12RootSignature*) override { NoteUnsupported("SetComputeRootSignature"); }
		void STDMETHODCALLTYPE SetGraphicsRootSignature(ID3D12RootSignature* layout) override;
		void STDMETHODCALLTYPE SetComputeRootDescriptorTable(UINT, D3D12_GPU_DESCRIPTOR_HANDLE) override { NoteUnsupported("SetComputeRootDescriptorTable"); }
		void STDMETHODCALLTYPE SetGraphicsRootDescriptorTable(UINT parameter, D3D12_GPU_DESCRIPTOR_HANDLE table) override;
		void STDMETHODCALLTYPE SetComputeRoot32BitConstant(UINT, UINT, UINT) override { NoteUnsupported("SetComputeRoot32BitConstant"); }
		void STDMETHODCALLTYPE SetGraphicsRoot32BitConstant(UINT parameter, UINT value, UINT offset) override;
		void STDMETHODCALLTYPE SetComputeRoot32BitConstants(UINT, UINT, const void*, UINT) override { NoteUnsupported("SetComputeRoot32BitConstants"); }
		void STDMETHODCALLTYPE SetGraphicsRoot32BitConstants(UINT parameter, UINT count, const void* values, UINT offset) override;
		void STDMETHODCALLTYPE SetComputeRootConstantBufferView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override { NoteUnsupported("SetComputeRootConstantBufferView"); }
		void STDMETHODCALLTYPE SetGraphicsRootConstantBufferView(UINT parameter, D3D12_GPU_VIRTUAL_ADDRESS address) override;
		void STDMETHODCALLTYPE SetComputeRootShaderResourceView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override { NoteUnsupported("SetComputeRootShaderResourceView"); }
		void STDMETHODCALLTYPE SetGraphicsRootShaderResourceView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override { NoteUnsupported("SetGraphicsRootShaderResourceView"); }
		void STDMETHODCALLTYPE SetComputeRootUnorderedAccessView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override { NoteUnsupported("SetComputeRootUnorderedAccessView"); }
		void STDMETHODCALLTYPE SetGraphicsRootUnorderedAccessView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override { NoteUnsupported("SetGraphicsRootUnorderedAccessView"); }
		void STDMETHODCALLTYPE IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* view) override;
		void STDMETHODCALLTYPE IASetVertexBuffers(UINT first, UINT count, const D3D12_VERTEX_BUFFER_VIEW* views) override;
		void STDMETHODCALLTYPE SOSetTargets(UINT, UINT, const D3D12_STREAM_OUTPUT_BUFFER_VIEW*) override { NoteUnsupported("SOSetTargets"); }
		void STDMETHODCALLTYPE OMSetRenderTargets(UINT count, const D3D12_CPU_DESCRIPTOR_HANDLE* targets, BOOL contiguous, const D3D12_CPU_DESCRIPTOR_HANDLE* depth) override;
		void STDMETHODCALLTYPE ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE target, D3D12_CLEAR_FLAGS flags, FLOAT depth, UINT8 stencil, UINT count, const D3D12_RECT* areas) override;
		void STDMETHODCALLTYPE ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE target, const FLOAT colour[4], UINT count, const D3D12_RECT* areas) override;
		void STDMETHODCALLTYPE ClearUnorderedAccessViewUint(D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const UINT[4], UINT, const D3D12_RECT*) override { NoteUnsupported("ClearUnorderedAccessViewUint"); }
		void STDMETHODCALLTYPE ClearUnorderedAccessViewFloat(D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const FLOAT[4], UINT, const D3D12_RECT*) override { NoteUnsupported("ClearUnorderedAccessViewFloat"); }
		void STDMETHODCALLTYPE DiscardResource(ID3D12Resource*, const D3D12_DISCARD_REGION*) override {}
		void STDMETHODCALLTYPE BeginQuery(ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT) override { NoteUnsupported("BeginQuery"); }
		void STDMETHODCALLTYPE EndQuery(ID3D12QueryHeap* heap, D3D12_QUERY_TYPE type, UINT index) override;
		void STDMETHODCALLTYPE ResolveQueryData(ID3D12QueryHeap* heap, D3D12_QUERY_TYPE type, UINT first, UINT count, ID3D12Resource* to, UINT64 offset) override;
		void STDMETHODCALLTYPE SetPredication(ID3D12Resource*, UINT64, D3D12_PREDICATION_OP) override { NoteUnsupported("SetPredication"); }
		void STDMETHODCALLTYPE SetMarker(UINT, const void*, UINT) override {}
		void STDMETHODCALLTYPE BeginEvent(UINT, const void*, UINT) override {}
		void STDMETHODCALLTYPE EndEvent() override {}
		void STDMETHODCALLTYPE ExecuteIndirect(ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64) override { NoteUnsupported("ExecuteIndirect"); }

	private:
		Command& Add(CommandKind kind);
		UINT KeepAreas(UINT count, const D3D12_RECT* areas);

		std::vector<Command> m_commands;
		std::vector<uint32_t> m_words;
		std::vector<D3D12_RECT> m_areas;
	};
}
