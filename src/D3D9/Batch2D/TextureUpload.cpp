#include "D3D9/Batch2D/TextureUpload.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Batch2D/TextureFormat.h"
#include "D3D9/Device12/Direct3D12FrontEnd.h"
#include "D3D9/Present12/ResourceBarrier.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace Batch2D {

namespace {

constexpr UINT kTopLevel = 0;
constexpr UINT kMostLevels = 16;

D3D12_RESOURCE_DESC TextureDesc(const D3DSURFACE_DESC& surface, DXGI_FORMAT format, UINT levels)
{
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = surface.Width;
	desc.Height = surface.Height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = static_cast<UINT16>(levels);
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	return desc;
}

bool MatchesTarget(ID3D12Resource* existing, const D3D12_RESOURCE_DESC& wanted)
{
	if (existing == nullptr)
		return false;

	const D3D12_RESOURCE_DESC current = existing->GetDesc();
	return current.Dimension == wanted.Dimension &&
		current.Width == wanted.Width &&
		current.Height == wanted.Height &&
		current.MipLevels == wanted.MipLevels &&
		current.Format == wanted.Format &&
		current.SampleDesc.Count == wanted.SampleDesc.Count;
}

bool BuildDesc(IDirect3DTexture9* texture, D3D12_RESOURCE_DESC& outDesc, D3DSURFACE_DESC& outSurface, UINT& outLevels)
{
	if (texture == nullptr || FAILED(texture->GetLevelDesc(kTopLevel, &outSurface)))
		return false;

	const DXGI_FORMAT format = ToTextureFormat(outSurface.Format);
	if (format == DXGI_FORMAT_UNKNOWN)
		return false;

	UINT levels = Device12::PopulatedMipLevels(texture);
	if (levels == 0)
		levels = 1;
	if (levels > kMostLevels)
		levels = kMostLevels;

	outLevels = levels;
	outDesc = TextureDesc(outSurface, format, levels);
	return true;
}

}

uint64_t TextureUpload::MeasureBytes(ID3D12Device* device, IDirect3DTexture9* texture, D3D12_RESOURCE_DESC* outDesc)
{
	if (device == nullptr)
		return 0;

	D3D12_RESOURCE_DESC desc = {};
	D3DSURFACE_DESC surface = {};
	UINT levels = 0;
	if (!BuildDesc(texture, desc, surface, levels))
		return 0;

	if (outDesc != nullptr)
		*outDesc = desc;

	UINT64 total = 0;
	device->GetCopyableFootprints(&desc, 0, levels, 0, nullptr, nullptr, nullptr, &total);
	return total == UINT64_MAX ? 0 : total;
}

bool TextureUpload::CreateResources(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, UINT64 uploadBytes,
	ID3D12Resource* existing, const StagingSlice* staging)
{
	if (MatchesTarget(existing, desc))
	{
		m_texture = ComRef<ID3D12Resource>::Share(existing);
	}
	else
	{
		const D3D12_HEAP_PROPERTIES gpu = { D3D12_HEAP_TYPE_DEFAULT };
		if (FAILED(device->CreateCommittedResource(&gpu, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
				__uuidof(ID3D12Resource), m_texture.OutVoid())))
		{
			return false;
		}
	}

	if (staging != nullptr && staging->buffer != nullptr && staging->mapped != nullptr && staging->size >= uploadBytes)
		return true;

	return SUCCEEDED(CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, uploadBytes, D3D12_RESOURCE_STATE_GENERIC_READ, m_upload));
}

bool TextureUpload::Fill(IDirect3DTexture9* texture, uint8_t* mapped,
	const D3D12_PLACED_SUBRESOURCE_FOOTPRINT* footprints, const UINT* rows, const UINT64* rowBytes, UINT levels)
{
	if (mapped == nullptr)
		return false;

	for (UINT level = 0; level < levels; ++level)
	{
		D3DLOCKED_RECT locked = {};
		if (FAILED(texture->LockRect(level, &locked, nullptr, D3DLOCK_READONLY)))
			return false;

		if (locked.pBits == nullptr || locked.Pitch <= 0)
		{
			texture->UnlockRect(level);
			return false;
		}

		const size_t copied = static_cast<size_t>(rowBytes[level] < static_cast<UINT64>(locked.Pitch)
			? rowBytes[level] : locked.Pitch);
		for (UINT row = 0; row < rows[level]; ++row)
		{
			memcpy(mapped + footprints[level].Offset + static_cast<size_t>(row) * footprints[level].Footprint.RowPitch,
				static_cast<const uint8_t*>(locked.pBits) + static_cast<size_t>(row) * locked.Pitch, copied);
		}

		texture->UnlockRect(level);
	}

	return true;
}

bool TextureUpload::Record(ID3D12Device* device, ID3D12GraphicsCommandList* list, IDirect3DTexture9* texture, char* status,
	size_t statusSize)
{
	return RecordInto(device, list, texture, nullptr, nullptr, nullptr, status, statusSize);
}

bool TextureUpload::RecordInto(ID3D12Device* device, ID3D12GraphicsCommandList* list, IDirect3DTexture9* texture,
	ID3D12Resource* existing, const StagingSlice* staging, uint64_t* usedBytes, char* status, size_t statusSize)
{
	if (device == nullptr || list == nullptr)
	{
		sprintf_s(status, statusSize, "no D3D12 device or command list for texture upload");
		return false;
	}

	D3DSURFACE_DESC surface = {};
	if (texture == nullptr || FAILED(texture->GetLevelDesc(kTopLevel, &surface)))
	{
		sprintf_s(status, statusSize, "the texture has no top level");
		return false;
	}

	const DXGI_FORMAT format = ToTextureFormat(surface.Format);
	if (format == DXGI_FORMAT_UNKNOWN)
	{
		sprintf_s(status, statusSize, "texture format %d has no Direct3D 12 match", static_cast<int>(surface.Format));
		return false;
	}

	UINT levels = Device12::PopulatedMipLevels(texture);
	if (levels == 0)
		levels = 1;
	if (levels > kMostLevels)
		levels = kMostLevels;

	const D3D12_RESOURCE_DESC desc = TextureDesc(surface, format, levels);
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprints[kMostLevels] = {};
	UINT rows[kMostLevels] = {};
	UINT64 rowBytes[kMostLevels] = {};
	UINT64 total = 0;
	device->GetCopyableFootprints(&desc, 0, levels, 0, footprints, rows, rowBytes, &total);
	if (total == 0 || total == UINT64_MAX)
	{
		sprintf_s(status, statusSize, "the %ux%u format %d texture footprint is invalid", surface.Width, surface.Height,
			static_cast<int>(surface.Format));
		return false;
	}

	const bool reusingTarget = MatchesTarget(existing, desc);
	const bool useSlice = staging != nullptr && staging->buffer != nullptr && staging->mapped != nullptr &&
		staging->size >= total;

	if (!CreateResources(device, desc, total, existing, useSlice ? staging : nullptr))
	{
		sprintf_s(status, statusSize, "the %ux%u format %d texture could not be created", surface.Width, surface.Height,
			static_cast<int>(surface.Format));
		return false;
	}

	bool filled = false;
	if (useSlice)
	{
		filled = Fill(texture, staging->mapped + staging->offset, footprints, rows, rowBytes, levels);
	}
	else
	{
		uint8_t* mapped = nullptr;
		const D3D12_RANGE nothingRead = { 0, 0 };
		if (SUCCEEDED(m_upload->Map(0, &nothingRead, reinterpret_cast<void**>(&mapped))))
		{
			filled = Fill(texture, mapped, footprints, rows, rowBytes, levels);
			m_upload->Unmap(0, nullptr);
		}
	}

	if (!filled)
	{
		sprintf_s(status, statusSize, "the %ux%u format %d texture could not be copied", surface.Width, surface.Height,
			static_cast<int>(surface.Format));
		return false;
	}

	if (reusingTarget)
	{
		const D3D12_RESOURCE_BARRIER toCopy = Transition(m_texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
			D3D12_RESOURCE_STATE_COPY_DEST);
		list->ResourceBarrier(1, &toCopy);
	}

	ID3D12Resource* const uploadResource = useSlice ? staging->buffer : m_upload.Get();
	const uint64_t baseOffset = useSlice ? staging->offset : 0;

	for (UINT level = 0; level < levels; ++level)
	{
		D3D12_TEXTURE_COPY_LOCATION to = {};
		to.pResource = m_texture.Get();
		to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		to.SubresourceIndex = level;

		D3D12_TEXTURE_COPY_LOCATION from = {};
		from.pResource = uploadResource;
		from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		from.PlacedFootprint = footprints[level];
		from.PlacedFootprint.Offset += baseOffset;

		list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
	}

	const D3D12_RESOURCE_BARRIER barrier = Transition(m_texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	list->ResourceBarrier(1, &barrier);

	if (usedBytes != nullptr)
		*usedBytes = useSlice ? total : 0;

	return true;
}

}
