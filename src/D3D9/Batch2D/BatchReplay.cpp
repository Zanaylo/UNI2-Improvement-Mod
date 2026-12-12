#include "D3D9/Batch2D/BatchReplay.h"

#include "Core/ComRef.h"
#include "Core/logger.h"
#include "D3D9/Batch2D/BatchDraw.h"
#include "D3D9/Batch2D/BatchHooks.h"
#include "D3D9/Batch2D/EffectBatchRenderer.h"
#include "D3D9/Batch2D/EffectDrawParts.h"
#include "D3D9/Batch2D/FixedBatchRenderer.h"
#include "D3D9/Batch2D/PixelDiff.h"
#include "D3D9/Batch2D/RegisterSnapshot.h"
#include "D3D9/Batch2D/ReplayResources.h"
#include "D3D9/Batch2D/ReplayRule.h"
#include "D3D9/Batch2D/SpriteBatcher.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Device/ScaledTargets.h"
#include "D3D9/Draw/BitmapFile.h"
#include "D3D9/Present12/CommandRing.h"
#include "D3D9/Present12/ResourceBarrier.h"

#include <d3d12.h>
#include <d3d9on12.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

using Batch2D::DiffResult;
using Batch2D::Readback;
using Batch2D::TextureSet;
using Batch2D::Unwrapped;
using BatchHooks::Batch;

constexpr int kMostBitmaps = 4;
constexpr size_t kReasonSize = 256;
constexpr int kMostRefusalsLogged = 16;

struct Totals
{
	int replayed;
	int identical;
	int differing;
	int failed;
	uint32_t worstDelta;
	uint32_t worstPixels;
};

struct Pending
{
	bool active;
	int index;
	ComRef<IDirect3DSurface9> target;
	D3DSURFACE_DESC targetDesc;
	Batch2D::CapturedBatch batch;
};

struct Snapshots
{
	ComRef<IDirect3DSurface9> before;
	ComRef<IDirect3DSurface9> after;
	UINT width;
	UINT height;
	D3DFORMAT format;
};

Batch2D::FixedBatchRenderer g_fixedRenderer;
Batch2D::EffectBatchRenderer g_effectRenderer;
CommandRing g_ring;
Snapshots g_snapshots = {};
Pending g_pending = {};
Totals g_totals = {};
Batch2D::ProgramCache g_programs;
Batch2D::RegisterSnapshot g_registers;
Batch2D::ReplayScope g_scope = Batch2D::ReplayScope::Fixed;
int g_next = 0;
int g_remaining = 0;
int g_seenThisTick = 0;
int g_bitmaps = 0;
int g_refusalsLogged = 0;
bool g_replayedThisTick = false;
bool g_armed = false;
bool g_finished = false;
bool g_rendererReady = false;
char g_status[160] = "not started";

void Fail(const char* reason)
{
	++g_totals.failed;
	LOG("[Batch2D] replay %d (%s) failed: %s", g_next, g_pending.batch.techniqueName, reason);
}

bool IsCandidate(const Batch& batch)
{
	const Batch2D::ReplayCandidate candidate = Batch2D::CandidateOf(batch, g_scope);
	const char* refusal = Batch2D::RefusalOf(candidate);
	if (refusal != nullptr && candidate.hasEffect && g_refusalsLogged < kMostRefusalsLogged)
	{
		++g_refusalsLogged;
		LOG("[Batch2D] an effect batch is not replayed: %s (fvf 0x%x stride %u primitive %u blend %u primitives %u)", refusal,
			batch.state.fvf, batch.geometry.stride, batch.state.primitive, batch.state.blend, batch.primitives);
	}

	return refusal == nullptr;
}

void ReleaseSnapshots()
{
	g_snapshots.before.Reset();
	g_snapshots.after.Reset();
	g_snapshots.width = 0;
	g_snapshots.height = 0;
}

bool EnsureSnapshots(IDirect3DDevice9* device, const D3DSURFACE_DESC& desc)
{
	if (g_snapshots.before && g_snapshots.width == desc.Width && g_snapshots.height == desc.Height &&
		g_snapshots.format == desc.Format)
		return true;

	ReleaseSnapshots();
	g_snapshots.width = desc.Width;
	g_snapshots.height = desc.Height;
	g_snapshots.format = desc.Format;

	return SUCCEEDED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE,
		g_snapshots.before.Out(), nullptr)) &&
		SUCCEEDED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE,
			g_snapshots.after.Out(), nullptr));
}

bool IsReadableTarget(const D3DSURFACE_DESC& desc)
{
	return desc.MultiSampleType == D3DMULTISAMPLE_NONE &&
		(desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8 || desc.Format == D3DFMT_A4R4G4B4);
}

bool Prepare(const Batch& batch)
{
	IDirect3DDevice9* device = SpriteBatcher::Device();
	if (device == nullptr)
	{
		strcpy_s(g_pending.batch.techniqueName, "unread");
		Fail("the game's device is not known yet");
		return false;
	}

	Batch2D::CaptureBatch(device, batch, g_pending.batch);
	if (FAILED(device->GetRenderTarget(0, g_pending.target.Out())))
	{
		Fail("the render target could not be read");
		return false;
	}

	if (ScaledTargets::IsScaled(g_pending.target.Get()))
	{
		Fail("the target is scaled by the internal resolution, so the game's draw is not the one replayed");
		return false;
	}

	g_pending.target->GetDesc(&g_pending.targetDesc);
	if (!IsReadableTarget(g_pending.targetDesc) || !EnsureSnapshots(device, g_pending.targetDesc))
	{
		char reason[kReasonSize] = {};
		sprintf_s(reason, "the %ux%u render target (format %d, multisample %d) is not one the replay copies",
			g_pending.targetDesc.Width, g_pending.targetDesc.Height, static_cast<int>(g_pending.targetDesc.Format),
			static_cast<int>(g_pending.targetDesc.MultiSampleType));
		Fail(reason);
		return false;
	}

	if (FAILED(device->StretchRect(g_pending.target.Get(), nullptr, g_snapshots.before.Get(), nullptr, D3DTEXF_NONE)))
	{
		Fail("StretchRect before the batch failed");
		return false;
	}

	g_pending.index = g_next;
	return true;
}

bool Record(ID3D12GraphicsCommandList* list, ID3D12Resource* target, TextureSet& textures, char* reason)
{
	const Batch2D::BatchRenderers renderers = { g_fixedRenderer, g_effectRenderer, g_programs };
	Batch2D::BatchTarget into = {};
	into.colour = target;
	into.colourCount = 1;
	into.depth = nullptr;
	into.depthFormat = DXGI_FORMAT_UNKNOWN;
	return Batch2D::RecordBatch(renderers, list, into, textures, g_registers, g_pending.batch, reason, kReasonSize);
}

void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
	const D3D12_RESOURCE_BARRIER barrier = Transition(resource, before, after);
	list->ResourceBarrier(1, &barrier);
}

void WriteBitmaps(const Batch2D::Image& game, const Batch2D::Image& ours)
{
	char leaf[64] = {};
	sprintf_s(leaf, "replay-%d-d3d9.bmp", g_pending.index);
	BitmapFile::Write(leaf, game.bytes, game.pitch, game.width, game.height);
	sprintf_s(leaf, "replay-%d-d3d12.bmp", g_pending.index);
	BitmapFile::Write(leaf, ours.bytes, ours.pitch, ours.width, ours.height);
	++g_bitmaps;
}

DiffResult Compare(const Batch2D::Image& game, const Batch2D::Image& ours, DXGI_FORMAT format)
{
	if (format == DXGI_FORMAT_B4G4R4A4_UNORM)
		return Batch2D::CompareNibblePixels(game, ours);

	if (format != DXGI_FORMAT_B8G8R8A8_UNORM && format != DXGI_FORMAT_B8G8R8X8_UNORM)
		return {};

	return Batch2D::ComparePixels(game, ours, g_pending.targetDesc.Format != D3DFMT_X8R8G8B8);
}

void Judge(Readback& ours, Readback& game, DXGI_FORMAT format)
{
	const Batch2D::Image ourImage = ours.Map();
	const Batch2D::Image gameImage = game.Map();
	const DiffResult diff = Compare(gameImage, ourImage, format);
	if (!diff.comparable)
		LOG("[Batch2D] replay %d: the target's Direct3D 12 format %d is not compared", g_pending.index, static_cast<int>(format));

	++g_totals.replayed;
	g_totals.identical += diff.comparable && diff.differing == 0 ? 1 : 0;
	g_totals.differing += diff.differing != 0 ? 1 : 0;
	g_totals.worstDelta = diff.mostDelta > g_totals.worstDelta ? diff.mostDelta : g_totals.worstDelta;
	g_totals.worstPixels = diff.differing > g_totals.worstPixels ? diff.differing : g_totals.worstPixels;

	const Batch2D::CapturedBatch& batch = g_pending.batch;
	LOG("[Batch2D] replay %d %s: %u pixels differ (most %u) x %u..%u y %u..%u | %ux%u format %u fvf 0x%x blend %u filter %u cull %lu alphatest %u ref %lu texture %p primitives %u scissor %ld,%ld..%ld,%ld viewport %lu,%lu %lux%lu",
		g_pending.index, batch.techniqueName, diff.differing, diff.mostDelta, diff.left, diff.right, diff.top, diff.bottom,
		gameImage.width, gameImage.height, g_pending.targetDesc.Format, batch.state.fvf, batch.state.blend, batch.state.filter,
		batch.cull, batch.alphaTest ? 1 : 0, batch.alphaReference, batch.texture, static_cast<unsigned>(batch.indices.size() / 3),
		batch.scissor.left, batch.scissor.top, batch.scissor.right, batch.scissor.bottom, batch.viewport.X, batch.viewport.Y,
		batch.viewport.Width, batch.viewport.Height);

	if (diff.differing != 0 && g_bitmaps < kMostBitmaps && format != DXGI_FORMAT_B4G4R4A4_UNORM)
		WriteBitmaps(gameImage, ourImage);

	ours.Unmap();
	game.Unmap();
}

void Replay()
{
	IDirect3DDevice9* device = SpriteBatcher::Device();
	ComRef<IDirect3DDevice9On12> on12;
	if (device == nullptr || FAILED(device->QueryInterface(__uuidof(IDirect3DDevice9On12), on12.OutVoid())))
	{
		Fail("the game's device is not a D3D9On12 device");
		return;
	}

	Unwrapped before(on12.Get(), g_snapshots.before.Get());
	Unwrapped after(on12.Get(), g_snapshots.after.Get());
	if (before.Failed() || after.Failed())
	{
		char reason[kReasonSize] = {};
		sprintf_s(reason, "unwrap: before 0x%08lx, after 0x%08lx", static_cast<unsigned long>(before.Result()),
			static_cast<unsigned long>(after.Result()));
		Fail(reason);
		return;
	}

	ID3D12Device* d3d12 = D3D9On12::Device();
	const DXGI_FORMAT targetFormat = before.Get()->GetDesc().Format;
	Readback ours;
	Readback game;
	if (!ours.Create(d3d12, before.Get()->GetDesc()) || !game.Create(d3d12, after.Get()->GetDesc()))
	{
		Fail("the readback buffers could not be created");
		return;
	}

	ID3D12GraphicsCommandList* list = g_ring.Begin();
	if (list == nullptr)
	{
		Fail("no command list");
		return;
	}

	char reason[kReasonSize] = {};
	bool drawn = false;
	{
		TextureSet textures(on12.Get(), d3d12, list);
		Barrier(list, before.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RENDER_TARGET);
		drawn = Record(list, before.Get(), textures, reason);
		Barrier(list, before.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
		Barrier(list, after.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
		ours.Copy(list, before.Get());
		game.Copy(list, after.Get());
		Barrier(list, before.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
		Barrier(list, after.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
		textures.Restore();

		const UINT64 value = g_ring.Submit(D3D9On12::Queue());
		before.SignalWith(g_ring.Fence(), value);
		after.SignalWith(g_ring.Fence(), value);
		textures.SignalWith(g_ring.Fence(), value);
		g_ring.WaitIdle();
		g_fixedRenderer.ReleaseUploads();
		g_effectRenderer.ReleaseUploads();
	}

	if (!drawn)
	{
		Fail(reason);
		return;
	}

	Judge(ours, game, targetFormat);
}

void ReleasePending()
{
	Batch2D::ReleaseBatch(g_pending.batch);
	g_pending.target.Reset();
	g_pending.active = false;
}

void Advance()
{
	++g_next;
	g_replayedThisTick = true;
	g_finished = --g_remaining <= 0;
}

class Replayer : public BatchHooks::IObserver
{
public:
	void BeforeFlush(const Batch& batch) override
	{
		if (!g_armed || g_finished || g_replayedThisTick || !IsCandidate(batch))
			return;

		if (g_seenThisTick++ != g_next)
			return;

		g_registers.Clear();
		g_pending.active = Prepare(batch);
		if (!g_pending.active)
		{
			ReleasePending();
			Advance();
		}
	}

	void AfterFlush(const Batch&) override
	{
		if (!g_pending.active)
			return;

		IDirect3DDevice9* device = SpriteBatcher::Device();
		if (device != nullptr &&
			SUCCEEDED(device->StretchRect(g_pending.target.Get(), nullptr, g_snapshots.after.Get(), nullptr, D3DTEXF_NONE)))
			Replay();
		else
			Fail("StretchRect after the batch failed");

		ReleasePending();
		Advance();
	}
};

Replayer g_replayer;

bool EnsureRenderer()
{
	if (g_rendererReady)
		return true;

	if (!D3D9On12::IsRunning() || !g_ring.Create(D3D9On12::Device()))
	{
		sprintf_s(g_status, "the game is not running on D3D9On12 ([Video] Renderer = d3d9on12 or d3d12)");
		return false;
	}

	g_rendererReady = g_fixedRenderer.Create(D3D9On12::Device(), g_status, sizeof(g_status)) &&
		g_effectRenderer.Create(D3D9On12::Device(), g_status, sizeof(g_status));
	return g_rendererReady;
}

void Finish()
{
	BatchHooks::RemoveObserver(&g_replayer);
	ReleaseSnapshots();
	g_effectRenderer.ForgetPipelines();
	g_programs.Clear();
	g_armed = false;
	g_finished = false;
	sprintf_s(g_status, "finished");
}

}

bool BatchReplay::Start(int first, int count, Batch2D::ReplayScope scope)
{
	if (g_armed || count <= 0 || first < 0)
		return false;

	if (!BatchHooks::Install(g_status, sizeof(g_status)) || !EnsureRenderer())
		return false;

	g_totals = {};
	g_scope = scope;
	g_next = first;
	g_remaining = count;
	g_seenThisTick = 0;
	g_bitmaps = 0;
	g_refusalsLogged = 0;
	g_replayedThisTick = true;
	g_finished = false;
	g_armed = BatchHooks::AddObserver(&g_replayer, true);
	sprintf_s(g_status, g_armed ? "replaying" : "the batch hooks are full");
	return g_armed;
}

void BatchReplay::Stop()
{
	if (g_armed)
		Finish();
}

bool BatchReplay::IsActive()
{
	return g_armed;
}

// Read after the flush, the effect's End had put the registers back and the BgGrade pass replayed black.
void BatchReplay::OnDraw(IDirect3DDevice9* device)
{
	if (!g_pending.active || g_registers.Taken())
		return;

	g_registers.Take(device);
}

std::string BatchReplay::Report()
{
	char text[320] = {};
	sprintf_s(text, "%s: %d replayed, %d identical, %d differ (worst %u pixels, most %u), %d failed, next %d, %d to go",
		g_status, g_totals.replayed, g_totals.identical, g_totals.differing, g_totals.worstPixels, g_totals.worstDelta,
		g_totals.failed, g_next, g_remaining);
	return text;
}

void BatchReplay::OnFrame()
{
	if (!g_armed)
		return;

	if (g_finished)
	{
		Finish();
		LOG("[Batch2D] %s", Report().c_str());
		return;
	}

	if (!g_replayedThisTick && g_seenThisTick <= g_next && g_seenThisTick > 0)
	{
		LOG("[Batch2D] replay %d: the tick had only %d candidate batches", g_next, g_seenThisTick);
		g_finished = true;
	}

	g_seenThisTick = 0;
	g_replayedThisTick = false;
}
