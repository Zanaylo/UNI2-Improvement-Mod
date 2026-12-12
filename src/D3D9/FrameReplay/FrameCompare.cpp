#include "D3D9/FrameReplay/FrameCompare.h"

#include "Core/ComRef.h"
#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Batch2D/ReplayResources.h"
#include "D3D9/Draw/BitmapFile.h"
#include "D3D9/Present12/ResourceBarrier.h"

#include <cstdio>

namespace FrameReplay {

namespace {

constexpr UINT kSingleSample = 1;

void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
	const D3D12_RESOURCE_BARRIER barrier = Transition(resource, before, after);
	list->ResourceBarrier(1, &barrier);
}

D3D12_RESOURCE_DESC SingleSampled(D3D12_RESOURCE_DESC desc)
{
	desc.SampleDesc = { kSingleSample, 0 };
	desc.Flags = D3D12_RESOURCE_FLAG_NONE;
	desc.Alignment = 0;
	return desc;
}

Batch2D::DiffResult Compare(const Batch2D::Image& game, const Batch2D::Image& ours, DXGI_FORMAT format, D3DFORMAT gameFormat)
{
	if (format == DXGI_FORMAT_B4G4R4A4_UNORM)
		return Batch2D::CompareNibblePixels(game, ours);

	if (format != DXGI_FORMAT_B8G8R8A8_UNORM && format != DXGI_FORMAT_B8G8R8X8_UNORM)
		return {};

	return Batch2D::ComparePixels(game, ours, gameFormat != D3DFMT_X8R8G8B8);
}

void WriteBitmaps(const char* leaf, const Batch2D::Image& game, const Batch2D::Image& ours)
{
	char name[96] = {};
	sprintf_s(name, "%s-d3d9.bmp", leaf);
	BitmapFile::Write(name, game.bytes, game.pitch, game.width, game.height);
	sprintf_s(name, "%s-d3d12.bmp", leaf);
	BitmapFile::Write(name, ours.bytes, ours.pitch, ours.width, ours.height);
}

}

TargetResult CompareWithGame(IDirect3DDevice9On12* on12, ID3D12Device* device, FrameCommands& commands, ShadowTargets& shadows,
	Shadow& shadow, const char* bitmapLeaf, char* reason, size_t capacity)
{
	TargetResult result = {};
	commands.Flush();
	Batch2D::Unwrapped game(on12, shadow.surface.Get());
	if (game.Failed())
	{
		sprintf_s(reason, capacity, "unwrap at the end of the tick: 0x%08lx", static_cast<unsigned long>(game.Result()));
		return result;
	}

	const D3D12_RESOURCE_DESC desc = shadow.resource->GetDesc();
	const D3D12_RESOURCE_DESC single = SingleSampled(desc);
	const bool multisampled = desc.SampleDesc.Count > kSingleSample;
	ComRef<ID3D12Resource> ourResolved;
	ComRef<ID3D12Resource> gameResolved;
	Batch2D::Readback ours;
	Batch2D::Readback theirs;
	ID3D12GraphicsCommandList* list = commands.List();
	if (list == nullptr || !ours.Create(device, single) || !theirs.Create(device, single) ||
		(multisampled && (FAILED(Batch2D::CreateTexture(device, single, D3D12_RESOURCE_STATE_RESOLVE_DEST, ourResolved)) ||
			FAILED(Batch2D::CreateTexture(device, single, D3D12_RESOURCE_STATE_RESOLVE_DEST, gameResolved)))))
	{
		sprintf_s(reason, capacity, "the readback of a %llux%u target could not be made", desc.Width, desc.Height);
		return result;
	}

	ID3D12Resource* ourSource = shadow.resource.Get();
	ID3D12Resource* gameSource = game.Get();
	if (multisampled)
	{
		shadows.Transition(shadow, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
		Barrier(list, game.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
		list->ResolveSubresource(ourResolved.Get(), 0, shadow.resource.Get(), 0, desc.Format);
		list->ResolveSubresource(gameResolved.Get(), 0, game.Get(), 0, desc.Format);
		Barrier(list, game.Get(), D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_COMMON);
		Barrier(list, ourResolved.Get(), D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
		Barrier(list, gameResolved.Get(), D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
		ourSource = ourResolved.Get();
		gameSource = gameResolved.Get();
	}
	else
	{
		shadows.Transition(shadow, D3D12_RESOURCE_STATE_COPY_SOURCE);
		Barrier(list, game.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
	}

	ours.Copy(list, ourSource);
	theirs.Copy(list, gameSource);
	if (!multisampled)
		Barrier(list, game.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);

	game.SignalWith(commands.Fence(), commands.Flush());
	commands.WaitIdle();

	const Batch2D::Image ourImage = ours.Map();
	const Batch2D::Image gameImage = theirs.Map();
	result.diff = Compare(gameImage, ourImage, desc.Format, shadow.desc.Format);
	result.compared = result.diff.comparable;
	if (!result.compared)
		sprintf_s(reason, capacity, "Direct3D 12 format %d is not compared", static_cast<int>(desc.Format));

	if (result.diff.differing != 0 && bitmapLeaf != nullptr && desc.Format != DXGI_FORMAT_B4G4R4A4_UNORM)
		WriteBitmaps(bitmapLeaf, gameImage, ourImage);

	ours.Unmap();
	theirs.Unmap();
	return result;
}

}
