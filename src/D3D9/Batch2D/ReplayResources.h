#pragma once

#include "Core/ComRef.h"
#include "D3D9/Batch2D/PixelDiff.h"
#include "D3D9/Batch2D/TextureUpload.h"

#include <d3d12.h>
#include <d3d9.h>
#include <d3d9on12.h>

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace Batch2D
{
	class Unwrapped
	{
	public:
		Unwrapped(IDirect3DDevice9On12* on12, IDirect3DResource9* resource);
		~Unwrapped();

		Unwrapped(const Unwrapped&) = delete;
		Unwrapped& operator=(const Unwrapped&) = delete;

		bool Failed() const { return m_resource != nullptr && !m_unwrapped; }
		HRESULT Result() const { return m_result; }
		ID3D12Resource* Get() const { return m_d3d12.Get(); }
		void SignalWith(ID3D12Fence* fence, UINT64 value);

	private:
		IDirect3DDevice9On12* m_on12;
		IDirect3DResource9* m_resource;
		ComRef<ID3D12Resource> m_d3d12;
		ID3D12Fence* m_fence = nullptr;
		UINT64 m_value = 0;
		HRESULT m_result = S_OK;
		bool m_unwrapped = false;
	};

	class Readback
	{
	public:
		bool Create(ID3D12Device* device, const D3D12_RESOURCE_DESC& texture);
		void Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* source) const;
		Image Map();
		void Unmap();

	private:
		ComRef<ID3D12Resource> m_buffer;
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT m_footprint = {};
	};

	class ITextureSource
	{
	public:
		virtual ~ITextureSource() = default;
		virtual bool Resolve(IDirect3DBaseTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity) = 0;
		virtual void Hold(IDirect3DBaseTexture9* texture) = 0;
	};

	class TextureSet : public ITextureSource
	{
	public:
		TextureSet(IDirect3DDevice9On12* on12, ID3D12Device* device, ID3D12GraphicsCommandList* list);
		~TextureSet() override;

		TextureSet(const TextureSet&) = delete;
		TextureSet& operator=(const TextureSet&) = delete;

		bool Resolve(IDirect3DBaseTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity) override;
		void Hold(IDirect3DBaseTexture9* texture) override;
		void Restore();
		void SignalWith(ID3D12Fence* fence, UINT64 value);
		void UploadOnly();

	private:
		bool Add(IDirect3DBaseTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity);

		IDirect3DDevice9On12* m_on12;
		ID3D12Device* m_device;
		ID3D12GraphicsCommandList* m_list;
		std::vector<std::unique_ptr<Unwrapped>> m_unwrapped;
		std::vector<std::unique_ptr<TextureUpload>> m_uploads;
		std::vector<IDirect3DBaseTexture9*> m_held;
		std::vector<std::pair<IDirect3DBaseTexture9*, ID3D12Resource*>> m_resolved;
		bool m_uploadOnly = false;
	};

	int PoolOf(IDirect3DBaseTexture9* texture);
}
