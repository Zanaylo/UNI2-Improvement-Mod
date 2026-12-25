#pragma once

#include "D3D9/Device11/Child.h"
#include "D3D9/Device11/CommandPlayer.h"
#include "D3D9/Device11/Context.h"

namespace Device11
{
	class Queue final : public Child<ID3D12CommandQueue>
	{
	public:
		Queue(ID3D12Device* device, Context& context, const AddressMap& addresses)
			: Child(device), m_context(context), m_player(context, addresses)
		{
		}

		void STDMETHODCALLTYPE UpdateTileMappings(ID3D12Resource*, UINT, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Heap*, UINT, const D3D12_TILE_RANGE_FLAGS*, const UINT*, const UINT*, D3D12_TILE_MAPPING_FLAGS) override { NoteUnsupported("UpdateTileMappings"); }
		void STDMETHODCALLTYPE CopyTileMappings(ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, D3D12_TILE_MAPPING_FLAGS) override { NoteUnsupported("CopyTileMappings"); }
		void STDMETHODCALLTYPE ExecuteCommandLists(UINT count, ID3D12CommandList* const* lists) override;
		void STDMETHODCALLTYPE SetMarker(UINT, const void*, UINT) override {}
		void STDMETHODCALLTYPE BeginEvent(UINT, const void*, UINT) override {}
		void STDMETHODCALLTYPE EndEvent() override {}
		HRESULT STDMETHODCALLTYPE Signal(ID3D12Fence* fence, UINT64 value) override;
		HRESULT STDMETHODCALLTYPE Wait(ID3D12Fence*, UINT64) override { return Unsupported("ID3D12CommandQueue::Wait"); }
		HRESULT STDMETHODCALLTYPE GetTimestampFrequency(UINT64* frequency) override;
		HRESULT STDMETHODCALLTYPE GetClockCalibration(UINT64*, UINT64*) override { return Unsupported("GetClockCalibration"); }
		D3D12_COMMAND_QUEUE_DESC STDMETHODCALLTYPE GetDesc() override { return {}; }

	private:
		Context& m_context;
		CommandPlayer m_player;
	};
}
