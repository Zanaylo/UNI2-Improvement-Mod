#include "D3D9/Device11/Resource.h"

#include "D3D9/Device11/Footprints.h"
#include "D3D9/Device11/StateTranslation.h"

#include <algorithm>
#include <cstring>

namespace Device11 {

namespace {

constexpr size_t kBufferAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
constexpr UINT kWidePixelBytes = 4;
constexpr uint8_t kOpaque = 0xFF;

class ViewLock
{
public:
	explicit ViewLock(SRWLOCK& lock) : m_lock(lock) { AcquireSRWLockExclusive(&m_lock); }
	~ViewLock() { ReleaseSRWLockExclusive(&m_lock); }
	ViewLock(const ViewLock&) = delete;
	ViewLock& operator=(const ViewLock&) = delete;

private:
	SRWLOCK& m_lock;
};

}

Resource::~Resource()
{
	if (m_bytes == nullptr)
		return;

	m_addresses.Remove(GetGPUVirtualAddress());
	_aligned_free(m_bytes);
}

HRESULT Resource::CreateBuffer(const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE heap)
{
	if (heap != D3D12_HEAP_TYPE_UPLOAD && heap != D3D12_HEAP_TYPE_READBACK)
		return Unsupported("a buffer outside the upload and readback heaps");

	if (desc.Width == 0 || desc.Width > UINT_MAX - kBufferAlignment)
		return E_INVALIDARG;

	const size_t bytes = static_cast<size_t>(desc.Width);
	m_bytes = static_cast<uint8_t*>(_aligned_malloc(bytes, kBufferAlignment));
	if (m_bytes == nullptr)
		return E_OUTOFMEMORY;

	memset(m_bytes, 0, bytes);
	m_desc = desc;
	m_heap = heap;
	m_addresses.Add(GetGPUVirtualAddress(), desc.Width, this);
	return S_OK;
}

HRESULT Resource::CreateTexture(const D3D12_RESOURCE_DESC& desc)
{
	if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.DepthOrArraySize != 1)
		return Unsupported("a texture that is not a single 2D image");

	// Direct3D 11 has no channel mapping in its views, so an L8 texture is stored already spread over RGB.
	const bool target = (TextureBindFlags(desc) & ~static_cast<UINT>(D3D11_BIND_SHADER_RESOURCE)) != 0;
	m_widened = desc.Format == DXGI_FORMAT_R8_UNORM && !target;

	D3D11_TEXTURE2D_DESC native = {};
	native.Width = static_cast<UINT>(desc.Width);
	native.Height = desc.Height;
	native.MipLevels = desc.MipLevels;
	native.ArraySize = 1;
	native.Format = m_widened ? DXGI_FORMAT_R8G8B8A8_UNORM : desc.Format;
	native.SampleDesc = desc.SampleDesc;
	native.Usage = D3D11_USAGE_DEFAULT;
	native.BindFlags = TextureBindFlags(desc);
	const HRESULT result = m_context.device->CreateTexture2D(&native, nullptr, m_texture.Out());
	if (FAILED(result))
		return result;

	m_desc = desc;
	return S_OK;
}

HRESULT Resource::Wrap(ID3D11Texture2D* texture)
{
	D3D11_TEXTURE2D_DESC native = {};
	texture->GetDesc(&native);
	m_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	m_desc.Width = native.Width;
	m_desc.Height = native.Height;
	m_desc.DepthOrArraySize = 1;
	m_desc.MipLevels = static_cast<UINT16>(native.MipLevels);
	m_desc.Format = native.Format;
	m_desc.SampleDesc = native.SampleDesc;
	m_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	m_texture = ComRef<ID3D11Texture2D>::Share(texture);
	return S_OK;
}

HRESULT Resource::Map(UINT, const D3D12_RANGE*, void** data)
{
	if (m_bytes == nullptr)
		return E_INVALIDARG;

	if (m_heap == D3D12_HEAP_TYPE_READBACK)
		FinishReads();

	m_mapped.fetch_add(1, std::memory_order_acq_rel);
	if (data != nullptr)
		*data = m_bytes;

	return S_OK;
}

void Resource::Unmap(UINT, const D3D12_RANGE*)
{
	m_written.store(true, std::memory_order_release);
	m_mapped.fetch_sub(1, std::memory_order_acq_rel);
}

D3D12_GPU_VIRTUAL_ADDRESS Resource::GetGPUVirtualAddress()
{
	return reinterpret_cast<uintptr_t>(m_bytes);
}

HRESULT Resource::WriteToSubresource(UINT, const D3D12_BOX*, const void*, UINT, UINT)
{
	return Unsupported("ID3D12Resource::WriteToSubresource");
}

HRESULT Resource::ReadFromSubresource(void*, UINT, UINT, UINT, const D3D12_BOX*)
{
	return Unsupported("ID3D12Resource::ReadFromSubresource");
}

HRESULT Resource::GetHeapProperties(D3D12_HEAP_PROPERTIES* properties, D3D12_HEAP_FLAGS* flags)
{
	if (properties != nullptr)
		*properties = { m_heap };

	if (flags != nullptr)
		*flags = D3D12_HEAP_FLAG_NONE;

	return S_OK;
}

ID3D11ShaderResourceView* Resource::TextureView(UINT levels)
{
	const ViewLock lock(m_viewLock);
	const bool everyLevel = levels >= m_desc.MipLevels;
	ComRef<ID3D11ShaderResourceView>& view = everyLevel ? m_allLevels : m_topLevel;
	if (view || !m_texture)
		return view.Get();

	if (everyLevel)
	{
		m_context.device->CreateShaderResourceView(m_texture.Get(), nullptr, view.Out());
		return view.Get();
	}

	D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
	desc.Format = m_widened ? DXGI_FORMAT_R8G8B8A8_UNORM : m_desc.Format;
	desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	desc.Texture2D.MipLevels = 1;
	m_context.device->CreateShaderResourceView(m_texture.Get(), &desc, view.Out());
	return view.Get();
}

ID3D11RenderTargetView* Resource::TargetView()
{
	const ViewLock lock(m_viewLock);
	if (!m_target && m_texture)
		m_context.device->CreateRenderTargetView(m_texture.Get(), nullptr, m_target.Out());

	return m_target.Get();
}

ID3D11DepthStencilView* Resource::DepthView(DXGI_FORMAT format)
{
	const ViewLock lock(m_viewLock);
	if (m_depth || !m_texture)
		return m_depth.Get();

	D3D11_DEPTH_STENCIL_VIEW_DESC desc = {};
	desc.Format = format != DXGI_FORMAT_UNKNOWN ? format : m_desc.Format;
	desc.ViewDimension = m_desc.SampleDesc.Count > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
	m_context.device->CreateDepthStencilView(m_texture.Get(), &desc, m_depth.Out());
	return m_depth.Get();
}

ID3D11Buffer* Resource::StaticCopy()
{
	if (!m_written.exchange(false, std::memory_order_acq_rel) && m_static)
		return m_static.Get();

	if (m_static)
	{
		m_context.immediate->UpdateSubresource(m_static.Get(), 0, nullptr, m_bytes, 0, 0);
		return m_static.Get();
	}

	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = static_cast<UINT>(m_desc.Width);
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER;
	const D3D11_SUBRESOURCE_DATA content = { m_bytes, 0, 0 };
	m_context.device->CreateBuffer(&desc, &content, m_static.Out());
	return m_static.Get();
}

void Resource::Fill(UINT level, UINT x, UINT y, const D3D12_SUBRESOURCE_FOOTPRINT& shape, const uint8_t* pixels)
{
	const UINT levelWidth = LevelSide(m_desc.Width, level);
	const UINT levelHeight = LevelSide(m_desc.Height, level);
	const bool whole = x == 0 && y == 0 && shape.Width >= levelWidth && shape.Height >= levelHeight;
	const D3D11_BOX box = { x, y, 0, x + shape.Width, y + shape.Height, 1 };
	const D3D11_BOX* const area = whole ? nullptr : &box;
	if (!m_widened)
	{
		m_context.immediate->UpdateSubresource(m_texture.Get(), level, area, pixels, shape.RowPitch, 0);
		return;
	}

	const UINT pitch = shape.Width * kWidePixelBytes;
	std::vector<uint8_t> wide(static_cast<size_t>(pitch) * shape.Height);
	for (UINT row = 0; row < shape.Height; ++row)
	{
		const uint8_t* from = pixels + static_cast<size_t>(row) * shape.RowPitch;
		uint8_t* to = wide.data() + static_cast<size_t>(row) * pitch;
		for (UINT column = 0; column < shape.Width; ++column, to += kWidePixelBytes)
		{
			memset(to, from[column], kWidePixelBytes - 1);
			to[kWidePixelBytes - 1] = kOpaque;
		}
	}

	m_context.immediate->UpdateSubresource(m_texture.Get(), level, area, wide.data(), pitch, 0);
}

void Resource::ReadTextureLater(ID3D11Texture2D* source, UINT level, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& to)
{
	D3D11_TEXTURE2D_DESC desc = {};
	source->GetDesc(&desc);
	desc.Width = LevelSide(desc.Width, level);
	desc.Height = LevelSide(desc.Height, level);
	desc.MipLevels = 1;
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	desc.MiscFlags = 0;

	PendingTexture pending = {};
	pending.to = to;
	if (FAILED(m_context.device->CreateTexture2D(&desc, nullptr, pending.copy.Out())))
	{
		NoteUnsupported("the readback of this texture");
		return;
	}

	m_context.immediate->CopySubresourceRegion(pending.copy.Get(), 0, 0, 0, 0, source, level, nullptr);
	const auto same = std::find_if(m_pendingTextures.begin(), m_pendingTextures.end(),
		[&to](const PendingTexture& other) { return other.to.Offset == to.Offset; });
	if (same != m_pendingTextures.end())
		*same = std::move(pending);
	else
		m_pendingTextures.push_back(std::move(pending));
}

void Resource::ReadStampsLater(const QueryHeap& heap, UINT first, UINT count, uint64_t offset)
{
	m_pendingStamps.clear();
	for (UINT index = 0; index < count; ++index)
	{
		m_pendingStamps.push_back({ ComRef<ID3D11Query>::Share(heap.Stamp(first + index)),
			offset + static_cast<uint64_t>(index) * sizeof(UINT64) });
	}
}

void Resource::FinishReads()
{
	const ContextLock lock(m_context);
	for (const PendingTexture& pending : m_pendingTextures)
		ReadTexture(pending);

	for (const PendingStamp& pending : m_pendingStamps)
		ReadStamp(pending);

	m_pendingTextures.clear();
	m_pendingStamps.clear();
}

void Resource::ReadTexture(const PendingTexture& pending)
{
	D3D11_MAPPED_SUBRESOURCE mapped = {};
	if (FAILED(m_context.immediate->Map(pending.copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return;

	const D3D12_SUBRESOURCE_FOOTPRINT& shape = pending.to.Footprint;
	const FormatBlock block = BlockOf(shape.Format);
	const UINT rows = block.side > 0 ? shape.Height / block.side : 0;
	const size_t rowBytes = block.side > 0 ? static_cast<size_t>(shape.Width / block.side) * block.bytes : 0;
	for (UINT row = 0; row < rows; ++row)
	{
		const uint64_t to = pending.to.Offset + static_cast<uint64_t>(row) * shape.RowPitch;
		if (to + rowBytes > ByteCount())
			break;

		memcpy(m_bytes + to, static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(row) * mapped.RowPitch, rowBytes);
	}

	m_context.immediate->Unmap(pending.copy.Get(), 0);
}

void Resource::ReadStamp(const PendingStamp& pending)
{
	UINT64 stamp = 0;
	if (!pending.query || pending.offset + sizeof(stamp) > ByteCount())
		return;

	HRESULT result = S_FALSE;
	while (result == S_FALSE)
		result = m_context.immediate->GetData(pending.query.Get(), &stamp, sizeof(stamp), 0);

	memcpy(m_bytes + pending.offset, &stamp, sizeof(stamp));
}

}
