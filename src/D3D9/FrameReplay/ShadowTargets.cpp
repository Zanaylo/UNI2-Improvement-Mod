#include "D3D9/FrameReplay/ShadowTargets.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Batch2D/ReplayResources.h"
#include "D3D9/Batch2D/TextureFormat.h"
#include "D3D9/FrameReplay/FrameRules.h"
#include "D3D9/Present12/ResourceBarrier.h"

#include <array>
#include <cstdio>
#include <optional>

namespace FrameReplay {

namespace {

constexpr int kMostRefreshed = 8;

DXGI_FORMAT NativeFormat(D3DFORMAT format, bool depth)
{
	if (depth)
	{
		switch (format)
		{
		case D3DFMT_D16:
			return DXGI_FORMAT_D16_UNORM;
		case D3DFMT_D24S8:
		case D3DFMT_D24X8:
			return DXGI_FORMAT_D24_UNORM_S8_UINT;
		case D3DFMT_D32:
		case D3DFMT_D32F_LOCKABLE:
			return DXGI_FORMAT_D32_FLOAT;
		default:
			return DXGI_FORMAT_D16_UNORM;
		}
	}

	if (format == D3DFMT_X8R8G8B8 || format == D3DFMT_A8R8G8B8)
		return DXGI_FORMAT_B8G8R8A8_UNORM;

	const DXGI_FORMAT mapped = Batch2D::ToTextureFormat(format);
	return mapped != DXGI_FORMAT_UNKNOWN ? mapped : DXGI_FORMAT_B8G8R8A8_UNORM;
}

// NVIDIA D3D12 rejects ALLOW_RENDER_TARGET on DXGI_FORMAT_B4G4R4A4_UNORM (used by CharaPointBlur).
DXGI_FORMAT SupportedTargetFormat(ID3D12Device* device, DXGI_FORMAT format, bool depth)
{
	if (device == nullptr)
		return format;

	D3D12_FEATURE_DATA_FORMAT_SUPPORT support = { format, D3D12_FORMAT_SUPPORT1_NONE, D3D12_FORMAT_SUPPORT2_NONE };
	if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))))
	{
		const D3D12_FORMAT_SUPPORT1 needed = depth
			? D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL
			: (D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_TEXTURE2D);
		if ((support.Support1 & needed) == needed)
			return format;
	}

	return depth ? DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_B8G8R8A8_UNORM;
}

UINT SupportedSampleCount(ID3D12Device* device, DXGI_FORMAT format, UINT samples)
{
	if (samples <= 1u || device == nullptr)
		return 1u;

	D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS levels = { format, samples, D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0 };
	if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &levels, sizeof(levels))) &&
		levels.NumQualityLevels > 0)
	{
		return samples;
	}

	return 1u;
}

}

void ShadowTargets::Attach(IDirect3DDevice9On12* on12, ID3D12Device* device, FrameCommands* commands, FrameCommands* setup)
{
	m_on12 = on12;
	m_device = device;
	m_commands = commands;
	m_setup = setup;
}

Shadow* ShadowTargets::Find(IDirect3DSurface9* surface)
{
	for (const std::unique_ptr<Shadow>& shadow : m_shadows)
	{
		if (shadow->surface.Get() == surface)
			return shadow.get();
	}

	return nullptr;
}

Shadow* ShadowTargets::Adopt(IDirect3DSurface9* surface, char* reason, size_t capacity)
{
	if (surface == nullptr)
	{
		sprintf_s(reason, capacity, "no surface is bound");
		return nullptr;
	}

	Shadow* known = Find(surface);
	if (known != nullptr)
	{
		known->seenTick = m_tick;
		return known;
	}

	auto shadow = std::make_unique<Shadow>();
	surface->AddRef();
	*shadow->surface.Out() = surface;
	surface->GetDesc(&shadow->desc);
	shadow->depth = (shadow->desc.Usage & D3DUSAGE_DEPTHSTENCIL) != 0;
	shadow->state = D3D12_RESOURCE_STATE_COMMON;
	shadow->seenTick = m_tick;
	const bool ready = m_on12 != nullptr ? CopyFromGame(*shadow, reason, capacity)
		: CreateNative(*shadow, reason, capacity);
	if (!ready || !CommandsReady(reason, capacity))
		return nullptr;

	m_shadows.push_back(std::move(shadow));
	return m_shadows.back().get();
}

bool ShadowTargets::Resync(IDirect3DSurface9* surface, char* reason, size_t capacity)
{
	Shadow* known = Find(surface);
	if (known == nullptr)
		return Adopt(surface, reason, capacity) != nullptr;

	if (m_on12 == nullptr)
		return true;

	m_commands->Flush();
	return CopyFromGame(*known, reason, capacity) && CommandsReady(reason, capacity);
}

// One list for every kept target: a list each, flushed twice, waited on the setup ring behind the predicted pictures for 30 ms a tick.
bool ShadowTargets::RefreshKept(char* reason, size_t capacity)
{
	if (m_on12 == nullptr)
		return true;

	ID3D12GraphicsCommandList* list = m_setup->List();
	if (list == nullptr)
	{
		sprintf_s(reason, capacity, "no command list for the copy");
		return false;
	}

	std::array<std::optional<Batch2D::Unwrapped>, kMostRefreshed> games;
	int count = 0;
	bool copied = true;
	for (const std::unique_ptr<Shadow>& shadow : m_shadows)
	{
		if (!IsKeptThisTick(*shadow))
			continue;

		if (count == kMostRefreshed)
		{
			sprintf_s(reason, capacity, "more than %d targets keep their content", kMostRefreshed);
			copied = false;
			break;
		}

		Batch2D::Unwrapped& game = games[count++].emplace(m_on12, shadow->surface.Get());
		if (game.Failed())
		{
			sprintf_s(reason, capacity, "unwrap of a kept %ux%u surface: 0x%08lx", shadow->desc.Width, shadow->desc.Height,
				static_cast<unsigned long>(game.Result()));
			copied = false;
			continue;
		}

		RecordCopy(list, *shadow, game.Get());
	}

	const UINT64 value = m_setup->Flush();
	for (int index = 0; index < count; ++index)
		games[index]->SignalWith(m_setup->Fence(), value);

	return copied;
}

void ShadowTargets::Transition(Shadow& shadow, D3D12_RESOURCE_STATES state)
{
	Move(m_commands->List(), shadow, state);
}

// Every program starts and ends with the shadows at rest, so a recorded tick can be run again in any order.
void ShadowTargets::RestAll()
{
	for (const std::unique_ptr<Shadow>& shadow : m_shadows)
		Transition(*shadow, D3D12_RESOURCE_STATE_COMMON);
}

void ShadowTargets::NoteFirstUse(Shadow& shadow, bool overwrites)
{
	if (shadow.usedTick == m_tick)
		return;

	shadow.usedTick = m_tick;
	shadow.keepsContent = shadow.keepsContent || !overwrites;
}

// Kept for the whole session, the menus' targets joined the battle's and passed the copy limit on every tick after a scene change.
bool ShadowTargets::IsKeptThisTick(const Shadow& shadow) const
{
	return KeptThisTick(shadow.keepsContent, shadow.usedTick, m_tick);
}

bool ShadowTargets::DroppedByGame(const Shadow& shadow)
{
	shadow.surface->AddRef();
	return shadow.surface->Release() == 1;
}

int ShadowTargets::CountDroppedByGame() const
{
	int dropped = 0;
	for (const std::unique_ptr<Shadow>& shadow : m_shadows)
		dropped += DroppedByGame(*shadow) ? 1 : 0;

	return dropped;
}

// Measured over menu and Training round trips: each one left about 7 shadows of targets the game had already released.
std::vector<std::unique_ptr<Shadow>> ShadowTargets::TakeDropped(uint32_t idleTicks)
{
	std::vector<std::unique_ptr<Shadow>> dropped;
	for (auto shadow = m_shadows.begin(); shadow != m_shadows.end();)
	{
		if (!ShadowCanBeForgotten(DroppedByGame(**shadow), (*shadow)->seenTick, m_tick, idleTicks))
		{
			++shadow;
			continue;
		}

		dropped.push_back(std::move(*shadow));
		shadow = m_shadows.erase(shadow);
	}

	return dropped;
}

bool ShadowTargets::PrepareScratch(Shadow& shadow)
{
	if (shadow.scratch)
		return true;

	D3D12_RESOURCE_DESC desc = shadow.resource->GetDesc();
	desc.Alignment = 0;
	return SUCCEEDED(Batch2D::CreateTexture(m_device, desc, D3D12_RESOURCE_STATE_COMMON, shadow.scratch));
}

void ShadowTargets::Move(ID3D12GraphicsCommandList* list, Shadow& shadow, D3D12_RESOURCE_STATES state)
{
	if (shadow.state == state || list == nullptr)
		return;

	const D3D12_RESOURCE_BARRIER barrier = ::Transition(shadow.resource.Get(), shadow.state, state);
	list->ResourceBarrier(1, &barrier);
	shadow.state = state;
}

bool ShadowTargets::CreateNative(Shadow& shadow, char* reason, size_t capacity)
{
	if (shadow.resource)
		return true;

	const DXGI_FORMAT format = SupportedTargetFormat(m_device, NativeFormat(shadow.desc.Format, shadow.depth), shadow.depth);
	UINT samples = shadow.desc.MultiSampleType == D3DMULTISAMPLE_NONE
		? 1u : static_cast<UINT>(shadow.desc.MultiSampleType);
	samples = SupportedSampleCount(m_device, format, samples);

	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = shadow.desc.Width > 0 ? shadow.desc.Width : 1u;
	desc.Height = shadow.desc.Height > 0 ? shadow.desc.Height : 1u;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = format;
	desc.SampleDesc.Count = samples;
	desc.SampleDesc.Quality = 0;
	desc.Flags = shadow.depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

	const HRESULT result = Batch2D::CreateTexture(m_device, desc, D3D12_RESOURCE_STATE_COMMON, shadow.resource);
	if (FAILED(result))
	{
		sprintf_s(reason, capacity, "the native D3D12 target (%ux%u fmt %d samples %u) failed (0x%08lx)",
			shadow.desc.Width, shadow.desc.Height, static_cast<int>(format), samples,
			static_cast<unsigned long>(result));
		return false;
	}

	return true;
}

bool ShadowTargets::CopyFromGame(Shadow& shadow, char* reason, size_t capacity)
{
	m_setup->Flush();
	Batch2D::Unwrapped game(m_on12, shadow.surface.Get());
	if (game.Failed())
	{
		sprintf_s(reason, capacity, "unwrap of a %ux%u format %d surface: 0x%08lx", shadow.desc.Width, shadow.desc.Height,
			static_cast<int>(shadow.desc.Format), static_cast<unsigned long>(game.Result()));
		return false;
	}

	if (!shadow.resource)
	{
		// The unwrapped MSAA target reports a 4 MB alignment, which CreateCommittedResource refuses.
		D3D12_RESOURCE_DESC desc = game.Get()->GetDesc();
		desc.Alignment = 0;
		if (FAILED(Batch2D::CreateTexture(m_device, desc, D3D12_RESOURCE_STATE_COMMON, shadow.resource)))
		{
			sprintf_s(reason, capacity, "the shadow of a %ux%u format %d surface could not be created", shadow.desc.Width,
				shadow.desc.Height, static_cast<int>(shadow.desc.Format));
			return false;
		}
	}

	ID3D12GraphicsCommandList* list = m_setup->List();
	if (list == nullptr)
	{
		sprintf_s(reason, capacity, "no command list for the copy");
		return false;
	}

	RecordCopy(list, shadow, game.Get());
	game.SignalWith(m_setup->Fence(), m_setup->Flush());
	return true;
}

void ShadowTargets::RecordCopy(ID3D12GraphicsCommandList* list, Shadow& shadow, ID3D12Resource* game)
{
	Move(list, shadow, D3D12_RESOURCE_STATE_COPY_DEST);
	D3D12_RESOURCE_BARRIER barrier = ::Transition(game, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
	list->ResourceBarrier(1, &barrier);
	list->CopyResource(shadow.resource.Get(), game);
	barrier = ::Transition(game, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
	list->ResourceBarrier(1, &barrier);
	Move(list, shadow, D3D12_RESOURCE_STATE_COMMON);
}

bool ShadowTargets::CommandsReady(char* reason, size_t capacity)
{
	if (m_commands->List() != nullptr)
		return true;

	sprintf_s(reason, capacity, "no command list after the copy");
	return false;
}

void ShadowTargets::Clear()
{
	m_shadows.clear();
}

}
