#include "D3D9/Batch2D/ReplayResources.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Present12/ResourceBarrier.h"

#include <cstdio>

namespace Batch2D {

Unwrapped::Unwrapped(IDirect3DDevice9On12* on12, IDirect3DResource9* resource) : m_on12(on12), m_resource(resource)
{
	if (m_resource == nullptr)
		return;

	m_result = m_on12->UnwrapUnderlyingResource(m_resource, D3D9On12::Queue(), __uuidof(ID3D12Resource), m_d3d12.OutVoid());
	m_unwrapped = SUCCEEDED(m_result);
}

Unwrapped::~Unwrapped()
{
	if (!m_unwrapped)
		return;

	m_d3d12.Reset();
	m_on12->ReturnUnderlyingResource(m_resource, m_fence != nullptr ? 1 : 0, &m_value, &m_fence);
}

void Unwrapped::SignalWith(ID3D12Fence* fence, UINT64 value)
{
	m_fence = fence;
	m_value = value;
}

bool Readback::Create(ID3D12Device* device, const D3D12_RESOURCE_DESC& texture)
{
	UINT64 total = 0;
	device->GetCopyableFootprints(&texture, 0, 1, 0, &m_footprint, nullptr, nullptr, &total);
	return SUCCEEDED(CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_STATE_COPY_DEST, m_buffer));
}

void Readback::Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* source) const
{
	D3D12_TEXTURE_COPY_LOCATION to = {};
	to.pResource = m_buffer.Get();
	to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	to.PlacedFootprint = m_footprint;

	D3D12_TEXTURE_COPY_LOCATION from = {};
	from.pResource = source;
	from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	from.SubresourceIndex = 0;

	list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
}

Image Readback::Map()
{
	uint8_t* bytes = nullptr;
	m_buffer->Map(0, nullptr, reinterpret_cast<void**>(&bytes));
	return { bytes, m_footprint.Footprint.Width, m_footprint.Footprint.Height, m_footprint.Footprint.RowPitch };
}

void Readback::Unmap()
{
	const D3D12_RANGE nothingWritten = { 0, 0 };
	m_buffer->Unmap(0, &nothingWritten);
}

TextureSet::TextureSet(IDirect3DDevice9On12* on12, ID3D12Device* device, ID3D12GraphicsCommandList* list)
	: m_on12(on12), m_device(device), m_list(list)
{
}

TextureSet::~TextureSet()
{
	m_unwrapped.clear();
	for (IDirect3DBaseTexture9* texture : m_held)
		texture->Release();
}

void TextureSet::Hold(IDirect3DBaseTexture9* texture)
{
	if (texture != nullptr)
		m_held.push_back(texture);
}

bool TextureSet::Resolve(IDirect3DBaseTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity)
{
	resource = nullptr;
	if (texture == nullptr)
		return true;

	for (const auto& resolved : m_resolved)
	{
		if (resolved.first != texture)
			continue;

		resource = resolved.second;
		return true;
	}

	if (!Add(texture, resource, reason, capacity))
		return false;

	m_resolved.emplace_back(texture, resource);
	return true;
}

bool TextureSet::Add(IDirect3DBaseTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity)
{
	if (texture->GetType() != D3DRTYPE_TEXTURE)
	{
		sprintf_s(reason, capacity, "a texture of type %d is not a 2D texture", static_cast<int>(texture->GetType()));
		return false;
	}

	if (PoolOf(texture) == D3DPOOL_MANAGED)
	{
		m_uploads.push_back(std::make_unique<TextureUpload>());
		if (!m_uploads.back()->Record(m_device, m_list, static_cast<IDirect3DTexture9*>(texture), reason, capacity))
			return false;

		resource = m_uploads.back()->Texture();
		return true;
	}

	if (m_uploadOnly)
	{
		sprintf_s(reason, capacity, "a pool %d texture would be unwrapped while the game draws", PoolOf(texture));
		return false;
	}

	m_unwrapped.push_back(std::make_unique<Unwrapped>(m_on12, texture));
	if (m_unwrapped.back()->Failed())
	{
		sprintf_s(reason, capacity, "unwrap of a pool %d texture: 0x%08lx", PoolOf(texture),
			static_cast<unsigned long>(m_unwrapped.back()->Result()));
		return false;
	}

	resource = m_unwrapped.back()->Get();
	const D3D12_RESOURCE_BARRIER barrier = Transition(resource, D3D12_RESOURCE_STATE_COMMON,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	m_list->ResourceBarrier(1, &barrier);
	return true;
}

void TextureSet::Restore()
{
	for (const std::unique_ptr<Unwrapped>& unwrapped : m_unwrapped)
	{
		if (unwrapped->Get() == nullptr)
			continue;

		const D3D12_RESOURCE_BARRIER barrier = Transition(unwrapped->Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
			D3D12_RESOURCE_STATE_COMMON);
		m_list->ResourceBarrier(1, &barrier);
	}
}

void TextureSet::SignalWith(ID3D12Fence* fence, UINT64 value)
{
	for (const std::unique_ptr<Unwrapped>& unwrapped : m_unwrapped)
		unwrapped->SignalWith(fence, value);
}

void TextureSet::UploadOnly()
{
	m_uploadOnly = true;
}

int PoolOf(IDirect3DBaseTexture9* texture)
{
	if (texture == nullptr || texture->GetType() != D3DRTYPE_TEXTURE)
		return -1;

	D3DSURFACE_DESC desc = {};
	static_cast<IDirect3DTexture9*>(texture)->GetLevelDesc(0, &desc);
	return static_cast<int>(desc.Pool);
}

}
