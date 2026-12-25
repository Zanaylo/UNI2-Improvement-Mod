#pragma once

#include "D3D9/Device11/AddressMap.h"
#include "D3D9/Device11/Child.h"
#include "D3D9/Device11/Context.h"
#include "D3D9/Device11/QueryHeap.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace Device11
{
	class Resource final : public Child<ID3D12Resource>
	{
	public:
		Resource(ID3D12Device* device, Context& context, AddressMap& addresses)
			: Child(device), m_context(context), m_addresses(addresses)
		{
		}

		~Resource() override;

		HRESULT CreateBuffer(const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE heap);
		HRESULT CreateTexture(const D3D12_RESOURCE_DESC& desc);
		HRESULT Wrap(ID3D11Texture2D* texture);

		HRESULT STDMETHODCALLTYPE Map(UINT subresource, const D3D12_RANGE* read, void** data) override;
		void STDMETHODCALLTYPE Unmap(UINT subresource, const D3D12_RANGE* written) override;
		D3D12_RESOURCE_DESC STDMETHODCALLTYPE GetDesc() override { return m_desc; }
		D3D12_GPU_VIRTUAL_ADDRESS STDMETHODCALLTYPE GetGPUVirtualAddress() override;
		HRESULT STDMETHODCALLTYPE WriteToSubresource(UINT, const D3D12_BOX*, const void*, UINT, UINT) override;
		HRESULT STDMETHODCALLTYPE ReadFromSubresource(void*, UINT, UINT, UINT, const D3D12_BOX*) override;
		HRESULT STDMETHODCALLTYPE GetHeapProperties(D3D12_HEAP_PROPERTIES* properties, D3D12_HEAP_FLAGS* flags) override;

		ID3D11Texture2D* Texture() const { return m_texture.Get(); }
		ID3D11ShaderResourceView* TextureView(UINT levels);
		ID3D11RenderTargetView* TargetView();
		ID3D11DepthStencilView* DepthView(DXGI_FORMAT format);

		const uint8_t* Bytes() const { return m_bytes; }
		uint64_t ByteCount() const { return m_desc.Width; }
		bool StaysMapped() const { return m_mapped.load(std::memory_order_acquire) > 0; }
		ID3D11Buffer* StaticCopy();

		void Fill(UINT level, UINT x, UINT y, const D3D12_SUBRESOURCE_FOOTPRINT& shape, const uint8_t* pixels);
		void ReadTextureLater(ID3D11Texture2D* source, UINT level, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& to);
		void ReadStampsLater(const QueryHeap& heap, UINT first, UINT count, uint64_t offset);

	private:
		struct PendingTexture
		{
			ComRef<ID3D11Texture2D> copy;
			D3D12_PLACED_SUBRESOURCE_FOOTPRINT to;
		};

		struct PendingStamp
		{
			ComRef<ID3D11Query> query;
			uint64_t offset;
		};

		void FinishReads();
		void ReadTexture(const PendingTexture& pending);
		void ReadStamp(const PendingStamp& pending);

		Context& m_context;
		AddressMap& m_addresses;
		D3D12_RESOURCE_DESC m_desc = {};
		D3D12_HEAP_TYPE m_heap = D3D12_HEAP_TYPE_DEFAULT;

		uint8_t* m_bytes = nullptr;
		std::atomic<int> m_mapped{ 0 };
		std::atomic<bool> m_written{ true };
		ComRef<ID3D11Buffer> m_static;
		std::vector<PendingTexture> m_pendingTextures;
		std::vector<PendingStamp> m_pendingStamps;

		ComRef<ID3D11Texture2D> m_texture;
		bool m_widened = false;
		SRWLOCK m_viewLock = SRWLOCK_INIT;
		ComRef<ID3D11ShaderResourceView> m_allLevels;
		ComRef<ID3D11ShaderResourceView> m_topLevel;
		ComRef<ID3D11RenderTargetView> m_target;
		ComRef<ID3D11DepthStencilView> m_depth;
	};
}
