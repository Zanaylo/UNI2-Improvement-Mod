#include "D3D9/Stage3D/StageReplay.h"

#include "Core/ComRef.h"
#include "Core/logger.h"
#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Batch2D/EffectBatchRenderer.h"
#include "D3D9/Batch2D/EffectDrawParts.h"
#include "D3D9/Batch2D/PixelDiff.h"
#include "D3D9/Batch2D/ReplayResources.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Draw/BitmapFile.h"
#include "D3D9/Present12/CommandRing.h"
#include "D3D9/Present12/ResourceBarrier.h"
#include "D3D9/Stage3D/EffectPasses.h"
#include "D3D9/Stage3D/PassDraw.h"
#include "D3D9/Stage3D/StageRules.h"

#include <d3d12.h>
#include <d3d9on12.h>

#include <cstdio>
#include <memory>
#include <vector>

namespace {

using Batch2D::Readback;
using Batch2D::TextureSet;
using Batch2D::Unwrapped;

constexpr size_t kReasonSize = 256;
constexpr int kMostBitmaps = 2;

struct Totals
{
	int replayed;
	int identical;
	int differing;
	int failed;
	uint32_t worstDelta;
	uint32_t worstPixels;
};

struct Copies
{
	ComRef<ID3D12Resource> before;
	ComRef<ID3D12Resource> after;
	ComRef<ID3D12Resource> depth;
	ComRef<ID3D12Resource> ours;
	ComRef<ID3D12Resource> game;
};

struct Range
{
	bool open;
	bool closeAfterDraw;
	bool failed;
	int drawn;
	ID3D12GraphicsCommandList* list;
	std::unique_ptr<TextureSet> textures;
	ComRef<IDirect3DDevice9On12> on12;
	ComRef<IDirect3DSurface9> target;
	char reason[kReasonSize];
};

Batch2D::EffectBatchRenderer g_renderer;
Batch2D::ProgramCache g_programs;
Batch2D::RegisterSnapshot g_registers;
CommandRing g_ring;
Copies g_copies;
Range g_range;
Totals g_totals = {};
int g_first = 0;
int g_count = 0;
int g_seen = 0;
int g_bitmaps = 0;
bool g_armed = false;
bool g_waitingForTick = false;
bool g_done = false;
bool g_rendererReady = false;
char g_status[160] = "not started";

void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
	const D3D12_RESOURCE_BARRIER barrier = Transition(resource, before, after);
	list->ResourceBarrier(1, &barrier);
}

bool SameShape(ID3D12Resource* resource, const D3D12_RESOURCE_DESC& desc)
{
	if (resource == nullptr)
		return false;

	const D3D12_RESOURCE_DESC current = resource->GetDesc();
	return current.Width == desc.Width && current.Height == desc.Height && current.Format == desc.Format &&
		current.SampleDesc.Count == desc.SampleDesc.Count;
}

bool CreateCopy(ID3D12Device* device, D3D12_RESOURCE_DESC desc, ComRef<ID3D12Resource>& copy)
{
	// The unwrapped MSAA target reports a 4 MB alignment, which CreateCommittedResource refuses for the resolved copy.
	desc.Alignment = 0;
	return SUCCEEDED(Batch2D::CreateTexture(device, desc, D3D12_RESOURCE_STATE_COMMON, copy));
}

void ReleaseCopies()
{
	g_copies.before.Reset();
	g_copies.after.Reset();
	g_copies.depth.Reset();
	g_copies.ours.Reset();
	g_copies.game.Reset();
}

bool EnsureCopies(ID3D12Device* device, const D3D12_RESOURCE_DESC& colour, const D3D12_RESOURCE_DESC& depth)
{
	if (SameShape(g_copies.before.Get(), colour) && SameShape(g_copies.depth.Get(), depth) && g_copies.after && g_copies.ours &&
		g_copies.game)
		return true;

	D3D12_RESOURCE_DESC resolved = colour;
	resolved.SampleDesc = { 1, 0 };
	resolved.Flags = D3D12_RESOURCE_FLAG_NONE;
	const bool created = CreateCopy(device, colour, g_copies.before) && CreateCopy(device, colour, g_copies.after) &&
		CreateCopy(device, depth, g_copies.depth) && CreateCopy(device, resolved, g_copies.ours) &&
		CreateCopy(device, resolved, g_copies.game);
	if (!created)
		ReleaseCopies();

	return created;
}

void ResetRange()
{
	g_range.textures.reset();
	g_range.target.Reset();
	g_range.on12.Reset();
	g_range.list = nullptr;
	g_range.open = false;
	g_range.closeAfterDraw = false;
	g_range.failed = false;
	g_range.drawn = 0;
	g_range.reason[0] = '\0';
}

void Fail(const char* reason)
{
	++g_totals.failed;
	LOG("[Stage3D] replay of stage draws %d..%d failed: %s", g_first, g_first + g_count - 1, reason);
}

bool CopyBefore(IDirect3DDevice9* device, IDirect3DSurface9* depthSurface, char* reason)
{
	Unwrapped colour(g_range.on12.Get(), g_range.target.Get());
	Unwrapped depth(g_range.on12.Get(), depthSurface);
	if (colour.Failed() || depth.Failed())
	{
		sprintf_s(reason, kReasonSize, "unwrap: colour 0x%08lx, depth 0x%08lx", static_cast<unsigned long>(colour.Result()),
			static_cast<unsigned long>(depth.Result()));
		return false;
	}

	if (!EnsureCopies(D3D9On12::Device(), colour.Get()->GetDesc(), depth.Get()->GetDesc()))
	{
		sprintf_s(reason, kReasonSize, "the stage copies could not be created");
		return false;
	}

	ID3D12GraphicsCommandList* list = g_ring.Begin();
	if (list == nullptr)
	{
		sprintf_s(reason, kReasonSize, "no command list");
		return false;
	}

	Barrier(list, colour.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
	Barrier(list, depth.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
	Barrier(list, g_copies.before.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
	Barrier(list, g_copies.depth.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
	list->CopyResource(g_copies.before.Get(), colour.Get());
	list->CopyResource(g_copies.depth.Get(), depth.Get());
	Barrier(list, colour.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
	Barrier(list, depth.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
	Barrier(list, g_copies.before.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
	Barrier(list, g_copies.depth.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_DEPTH_WRITE);

	const UINT64 value = g_ring.Submit(D3D9On12::Queue());
	colour.SignalWith(g_ring.Fence(), value);
	depth.SignalWith(g_ring.Fence(), value);
	return true;
}

bool OpenRange(IDirect3DDevice9* device, char* reason)
{
	ComRef<IDirect3DSurface9> depth;
	if (FAILED(device->QueryInterface(__uuidof(IDirect3DDevice9On12), g_range.on12.OutVoid())) ||
		FAILED(device->GetRenderTarget(0, g_range.target.Out())) || FAILED(device->GetDepthStencilSurface(depth.Out())))
	{
		sprintf_s(reason, kReasonSize, "the device, its target or its depth surface could not be read");
		return false;
	}

	if (!CopyBefore(device, depth.Get(), reason))
		return false;

	g_range.list = g_ring.Begin();
	if (g_range.list == nullptr)
	{
		sprintf_s(reason, kReasonSize, "no command list for the replay");
		return false;
	}

	g_range.textures = std::make_unique<TextureSet>(g_range.on12.Get(), D3D9On12::Device(), g_range.list);
	g_range.textures->UploadOnly();
	g_range.open = true;
	return true;
}

bool RecordDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, char* reason)
{
	const Stage3D::PassRenderer renderer = { g_renderer, g_programs, g_registers };
	const Stage3D::PassTarget target = { g_copies.before.Get(), g_copies.depth.Get() };
	return Stage3D::RecordPassDraw(device, call, renderer, *g_range.textures, g_range.list, target, reason, kReasonSize);
}

void WriteBitmaps(const Batch2D::Image& game, const Batch2D::Image& ours)
{
	char leaf[64] = {};
	sprintf_s(leaf, "replay-stage-%d-%d-d3d9.bmp", g_first, g_count);
	BitmapFile::Write(leaf, game.bytes, game.pitch, game.width, game.height);
	sprintf_s(leaf, "replay-stage-%d-%d-d3d12.bmp", g_first, g_count);
	BitmapFile::Write(leaf, ours.bytes, ours.pitch, ours.width, ours.height);
	++g_bitmaps;
}

void Judge(Readback& ours, Readback& game)
{
	const Batch2D::Image ourImage = ours.Map();
	const Batch2D::Image gameImage = game.Map();
	const Batch2D::DiffResult diff = Batch2D::ComparePixels(gameImage, ourImage, true);

	++g_totals.replayed;
	g_totals.identical += diff.comparable && diff.differing == 0 ? 1 : 0;
	g_totals.differing += diff.differing != 0 ? 1 : 0;
	g_totals.worstDelta = diff.mostDelta > g_totals.worstDelta ? diff.mostDelta : g_totals.worstDelta;
	g_totals.worstPixels = diff.differing > g_totals.worstPixels ? diff.differing : g_totals.worstPixels;

	LOG("[Stage3D] replay of stage draws %d..%d (%d drawn): %u pixels differ (most %u) x %u..%u y %u..%u | %ux%u", g_first,
		g_first + g_count - 1, g_range.drawn, diff.differing, diff.mostDelta, diff.left, diff.right, diff.top, diff.bottom,
		gameImage.width, gameImage.height);

	if (diff.differing != 0 && g_bitmaps < kMostBitmaps)
		WriteBitmaps(gameImage, ourImage);

	ours.Unmap();
	game.Unmap();
}

void RecordCompare(ID3D12GraphicsCommandList* list, ID3D12Resource* gameTarget, Readback& ours, Readback& game)
{
	const DXGI_FORMAT format = g_copies.before->GetDesc().Format;
	Barrier(list, gameTarget, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
	Barrier(list, g_copies.after.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
	list->CopyResource(g_copies.after.Get(), gameTarget);
	Barrier(list, gameTarget, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
	Barrier(list, g_copies.after.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
	Barrier(list, g_copies.before.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
	Barrier(list, g_copies.ours.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_DEST);
	Barrier(list, g_copies.game.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_DEST);
	list->ResolveSubresource(g_copies.ours.Get(), 0, g_copies.before.Get(), 0, format);
	list->ResolveSubresource(g_copies.game.Get(), 0, g_copies.after.Get(), 0, format);
	Barrier(list, g_copies.ours.Get(), D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
	Barrier(list, g_copies.game.Get(), D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
	ours.Copy(list, g_copies.ours.Get());
	game.Copy(list, g_copies.game.Get());
	Barrier(list, g_copies.ours.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
	Barrier(list, g_copies.game.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
	Barrier(list, g_copies.after.Get(), D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_COMMON);
	Barrier(list, g_copies.before.Get(), D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_COMMON);
}

void CloseRange(bool compare)
{
	ID3D12GraphicsCommandList* list = g_range.list;
	ID3D12Device* device = D3D9On12::Device();
	Unwrapped gameTarget(g_range.on12.Get(), compare ? g_range.target.Get() : nullptr);
	Readback ours;
	Readback game;
	D3D12_RESOURCE_DESC resolved = g_copies.ours->GetDesc();
	const bool comparing = compare && !gameTarget.Failed() && ours.Create(device, resolved) && game.Create(device, resolved);
	if (compare && !comparing)
		sprintf_s(g_range.reason, "the game's target could not be unwrapped or read back (0x%08lx)",
			static_cast<unsigned long>(gameTarget.Result()));

	if (comparing)
		RecordCompare(list, gameTarget.Get(), ours, game);
	else
	{
		Barrier(list, g_copies.before.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
	}

	Barrier(list, g_copies.depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COMMON);
	g_range.textures->Restore();

	const UINT64 value = g_ring.Submit(D3D9On12::Queue());
	gameTarget.SignalWith(g_ring.Fence(), value);
	g_range.textures->SignalWith(g_ring.Fence(), value);
	g_ring.WaitIdle();
	g_renderer.ReleaseUploads();

	if (comparing)
		Judge(ours, game);
	else
		Fail(g_range.reason);

	ResetRange();
	g_done = true;
}

bool IsCandidate(IDirect3DDevice9* device)
{
	DWORD fvf = 0;
	device->GetFVF(&fvf);

	ComRef<IDirect3DSurface9> target;
	D3DSURFACE_DESC desc = {};
	if (FAILED(device->GetRenderTarget(0, target.Out())) || !target || FAILED(target->GetDesc(&desc)))
		return false;

	return Stage3D::IsStageDraw(fvf, desc.MultiSampleType);
}

bool EnsureRenderer()
{
	if (g_rendererReady)
		return true;

	if (!D3D9On12::IsRunning() || !g_ring.Create(D3D9On12::Device()))
	{
		sprintf_s(g_status, "the game is not running on D3D9On12 ([Video] Renderer = d3d9on12 or d3d12)");
		return false;
	}

	g_rendererReady = g_renderer.Create(D3D9On12::Device(), g_status, sizeof(g_status));
	return g_rendererReady;
}

void Finish()
{
	g_armed = false;
	g_renderer.ForgetPipelines();
	g_programs.Clear();
	EffectPasses::Watch(false);
	sprintf_s(g_status, "finished");
	LOG("[Stage3D] %s", StageReplay::Report().c_str());
}

}

bool StageReplay::Start(int first, int count)
{
	if (g_armed || first < 0 || count <= 0 || count > static_cast<int>(Batch2D::EffectBatchRenderer::kMostDraws))
		return false;

	if (!EnsureRenderer() || !EffectPasses::Install(g_status, sizeof(g_status)))
		return false;

	EffectPasses::Watch(true);
	g_totals = {};
	ResetRange();
	g_first = first;
	g_count = count;
	g_seen = 0;
	g_bitmaps = 0;
	g_done = false;
	g_waitingForTick = true;
	g_armed = true;
	sprintf_s(g_status, "replaying");
	return true;
}

void StageReplay::Stop()
{
	if (g_armed && !g_range.open)
		Finish();
}

bool StageReplay::IsActive()
{
	return g_armed;
}

std::string StageReplay::Report()
{
	char text[320] = {};
	sprintf_s(text, "%s: draws %d..%d, %d replayed, %d identical, %d differ (worst %u pixels, most %u), %d failed", g_status, g_first,
		g_first + g_count - 1, g_totals.replayed, g_totals.identical, g_totals.differing, g_totals.worstPixels, g_totals.worstDelta,
		g_totals.failed);
	return text;
}

void StageReplay::OnFrame()
{
	if (!g_armed)
		return;

	if (g_range.open)
	{
		sprintf_s(g_range.reason, "the tick had only %d stage draws", g_seen);
		CloseRange(false);
	}

	if (g_done)
	{
		Finish();
		return;
	}

	g_waitingForTick = false;
	g_seen = 0;
}

void StageReplay::BeforeDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& draw)
{
	if (!g_armed || g_waitingForTick || g_done || !IsCandidate(device))
		return;

	const int index = g_seen++;
	if (index < g_first || index >= g_first + g_count)
		return;

	if (index == g_first && !OpenRange(device, g_range.reason))
	{
		Fail(g_range.reason);
		ResetRange();
		g_done = true;
		return;
	}

	g_range.closeAfterDraw = index == g_first + g_count - 1;
	if (g_range.failed)
		return;

	g_range.failed = !RecordDraw(device, draw, g_range.reason);
	g_range.drawn += g_range.failed ? 0 : 1;
}

void StageReplay::AfterDraw(IDirect3DDevice9*)
{
	if (g_range.open && g_range.closeAfterDraw)
		CloseRange(!g_range.failed);
}
