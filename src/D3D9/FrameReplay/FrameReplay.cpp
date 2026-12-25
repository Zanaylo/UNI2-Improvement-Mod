#include "D3D9/FrameReplay/FrameReplay.h"

#include "Core/ComRef.h"
#include "Core/ModuleName.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Batch2D/BatchDraw.h"
#include "D3D9/Batch2D/BatchHooks.h"
#include "D3D9/Batch2D/BatchReplay.h"
#include "D3D9/Batch2D/EffectCalls.h"
#include "D3D9/Batch2D/EffectBatchRenderer.h"
#include "D3D9/Batch2D/EffectDrawParts.h"
#include "D3D9/Batch2D/FixedBatchRenderer.h"
#include "D3D9/Batch2D/FixedStateTranslation.h"
#include "D3D9/Batch2D/RegisterSnapshot.h"
#include "D3D9/Batch2D/ScreenPassRenderer.h"
#include "D3D9/Batch2D/SpriteBatcher.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/FrameList/FrameListProbe.h"
#include "D3D9/FrameReplay/FrameClock.h"
#include "D3D9/FrameReplay/FrameGeometry.h"
#include "D3D9/FrameReplay/FrameCommands.h"
#include "D3D9/FrameReplay/FrameCompare.h"
#include "D3D9/FrameReplay/FrameRules.h"
#include "D3D9/FrameReplay/FrameTextures.h"
#include "D3D9/FrameReplay/LabelCosts.h"
#include "D3D9/FrameReplay/MatrixSites.h"
#include "D3D9/FrameReplay/ProgramSlots.h"
#include "D3D9/FrameReplay/RecordCost.h"
#include "D3D9/FrameReplay/ShadowTargets.h"
#include "D3D9/Present12/CommandRing.h"
#include "D3D9/Present12/Presenter.h"
#include "D3D9/Present12/PicturePredictor.h"
#include "D3D9/Post/HlslCompiler.h"
#include "D3D9/Post/SceneUpscale.h"
#include "D3D9/Present12/ResourceBarrier.h"
#include "D3D9/Stage3D/EffectPasses.h"
#include "D3D9/Stage3D/PassDraw.h"
#include "D3D9/Stage3D/StageReplay.h"
#include "D3D9/Stage3D/StageRules.h"
#include "Game/Engine/Camera.h"
#include "Game/Engine/MemoryMap.h"

#include <d3d12.h>
#include <d3d9on12.h>

#include <atomic>
#include <cfloat>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

namespace {

using FrameReplay::Shadow;

constexpr size_t kReasonSize = 256;
constexpr int kMostRefusalsLogged = 24;
constexpr int kMostOthersLogged = 8;
constexpr int kMostChecksLogged = 12;
constexpr int kMostDifferingBitmaps = 8;
constexpr uint32_t kMostClearRects = 16;
constexpr DWORD kMostTargets = 4;
constexpr DWORD kDepthClears = D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
constexpr int kWarmUpTicks = 1;
constexpr int kMostLabelsLogged = 20;
constexpr int kMostMatrixLines = 4000;
constexpr int kMatrixFloats = 16;
constexpr int kNoSlot = FrameReplay::ProgramSlots::kNone;
constexpr int kSpareMemory = FrameReplay::ProgramSlots::kSlots;
constexpr int kLiveReportEvery = 3600;
constexpr int kShadowCountEvery = 60;
constexpr uint32_t kShadowIdleTicks = 120;
constexpr int kMostCheckBitmaps = 4;
constexpr uint32_t kFirstCheckBitmap = 8;
constexpr float kOneTickAhead = 1.0f;
constexpr const char* kSteamOverlay = "gameoverlayrenderer.dll";

struct Tick
{
	int batches;
	int emptyBatches;
	int passDraws;
	int otherDraws;
	int recorded;
	int refused;
	int clears;
	int copies;
	int resyncs;
	int failures;
	int events;
	int checksLogged;
};

struct Totals
{
	int ticks;
	int targets;
	int identical;
	int differing;
	int uncompared;
	uint32_t worstPixels;
	uint32_t worstDelta;
	int recorded;
	int refused;
	int resyncs;
	int failures;
};

struct DrawTargets
{
	ComRef<IDirect3DSurface9> colour;
	ComRef<IDirect3DSurface9> extraColours[kMostTargets - 1];
	UINT colourCount;
	ComRef<IDirect3DSurface9> depth;
};

struct Candidate
{
	float* worldAt;
	float* viewAt;
	float world[kMatrixFloats];
	float view[kMatrixFloats];
};

struct LiveTotals
{
	uint32_t serial;
	int published;
	int broken;
	int tainted;
	int noSlot;
	int noPicture;
	int candidates;
	int sites;
	int moving;
	int unmatched;
	int checks;
	int steamDraws;
	int keptTargets;
	int shadows;
	int droppedShadows;
	int forgottenShadows;
	UINT mostEffectDraws;
	UINT mostFixedDraws;
	uint64_t mostEffectBytes;
	uint64_t mostFixedBytes;
	uint64_t replayPixels;
	uint64_t holdPixels;
	uint64_t predictedPixels;
	double holdError;
	double predictedError;
};

Batch2D::FixedBatchRenderer g_fixed;
Batch2D::EffectBatchRenderer g_effect;
Batch2D::ScreenPassRenderer g_screen;
Batch2D::ProgramCache g_programs;
Batch2D::RegisterSnapshot g_registers;
FrameReplay::FrameCommands g_commands;
FrameReplay::ShadowTargets g_shadows;
FrameReplay::FrameTextures g_textures;
FrameReplay::FrameGeometry g_geometry;
FrameReplay::FrameClock g_clock;
FrameReplay::CostTotals g_costs;
FrameReplay::LabelCosts g_labels;
FrameReplay::LabelCosts g_warmUpLabels;
ComRef<IDirect3DDevice9On12> g_on12;
ComRef<ID3D12DescriptorHeap> g_targetHeap;
ComRef<ID3D12DescriptorHeap> g_depthHeap;
Batch2D::CapturedBatch g_batch = {};
const char* g_flushRefusal = nullptr;
Shadow* g_flushColour = nullptr;
Shadow* g_flushExtraColours[kMostTargets - 1] = {};
UINT g_flushColourCount = 1;
Shadow* g_flushDepth = nullptr;
char g_flushFailure[kReasonSize] = {};
DrawTargets g_flush;
DrawTargets g_draw;
Tick g_tick = {};
Totals g_totals = {};
int g_ticksLeft = 0;
int g_refusalsLogged = 0;
int g_othersLogged = 0;
int g_matrixLines = 0;
std::atomic<bool> g_armed = false;
std::atomic<bool> g_stopAsked = false;
FrameReplay::Mode g_mode = FrameReplay::Mode::Independent;
bool g_recording = false;
bool g_inFlush = false;
bool g_flushDrew = false;
bool g_flushRecorded = false;
bool g_resyncAfterDraw = false;
bool g_unobservedPending = false;
bool g_inScreenPass = false;
bool g_foreignLogged = false;
bool g_rendererReady = false;
char g_status[160] = "not started";
FrameReplay::FrameCommands g_setup;
FrameReplay::ProgramSlots g_slots;
std::vector<Candidate> g_candidates;
LiveTotals g_live = {};
bool g_tainted = false;
bool g_taintedByMod = false;
bool g_modEffectsBlock = false;
bool g_pictureClean = false;
uint32_t g_pictureSerial = 0;
ComRef<ID3D12Resource> g_lastPicture;
ComRef<ID3D12Resource> g_presentedCopy;
SRWLOCK g_queueLock = SRWLOCK_INIT;
std::vector<std::string> g_loggedReasons;
bool g_nativeMode = false;
bool g_effectPassesReady = false;
std::atomic<bool> g_wantProbe{ false };
IDirect3DDevice9* g_nativeDevice = nullptr;
ComRef<ID3DBlob> g_blitPixelShader;
int g_lastSlot = kNoSlot;
uint32_t g_lastSerial = 0;
bool g_startedProbe = false;

bool IsTimed(FrameReplay::Mode mode)
{
	return mode == FrameReplay::Mode::Timed || mode == FrameReplay::Mode::TimedSpan;
}

Batch2D::IRecordClock& Clock()
{
	return IsTimed(g_mode) ? static_cast<Batch2D::IRecordClock&>(g_clock) : Batch2D::NoClock();
}

bool KeepsShadows(FrameReplay::Mode mode)
{
	return mode == FrameReplay::Mode::Chained || IsTimed(mode) || mode == FrameReplay::Mode::Predict ||
		mode == FrameReplay::Mode::PredictCheck;
}

void LabelNext(const char* what, const Shadow* target)
{
	if (g_mode != FrameReplay::Mode::Timed || target == nullptr)
		return;

	char label[FrameReplay::LabelCost::kLabelSize] = {};
	sprintf_s(label, "%s -> %ux%u%s", what, target->desc.Width, target->desc.Height,
		target->desc.MultiSampleType != D3DMULTISAMPLE_NONE ? " msaa" : "");
	g_clock.Label(label);
}

bool ShouldLogReason(const char* what, const char* reason)
{
	if (g_loggedReasons.size() >= 64)
		return false;

	std::string key = std::string(what) + "|" + reason;
	for (const std::string& seen : g_loggedReasons)
	{
		if (seen == key)
			return false;
	}
	g_loggedReasons.push_back(std::move(key));
	return true;
}

void Refuse(const char* what, const char* reason)
{
	++g_tick.refused;
	if (ShouldLogReason(what, reason))
		LOG("[FrameReplay] tick %d: %s not replayed: %s", g_totals.ticks, what, reason);
}

void Fail(const char* what, const char* reason)
{
	++g_tick.failures;
	if (ShouldLogReason(what, reason))
		LOG("[FrameReplay] tick %d: %s failed: %s", g_totals.ticks, what, reason);
}

void ResetTargets(DrawTargets& targets)
{
	targets.colour.Reset();
	for (ComRef<IDirect3DSurface9>& extra : targets.extraColours)
		extra.Reset();
	targets.colourCount = 0;
	targets.depth.Reset();
}

void ReadTargets(IDirect3DDevice9* device, DrawTargets& targets)
{
	ResetTargets(targets);
	if (SUCCEEDED(device->GetRenderTarget(0, targets.colour.Out())) && targets.colour)
		targets.colourCount = 1;

	device->GetDepthStencilSurface(targets.depth.Out());
	for (DWORD index = 1; index < kMostTargets; ++index)
	{
		if (SUCCEEDED(device->GetRenderTarget(index, targets.extraColours[index - 1].Out())) &&
			targets.extraColours[index - 1])
		{
			targets.colourCount = index + 1;
		}
	}
}

void Resync(IDirect3DSurface9* surface)
{
	if (surface == nullptr || g_nativeMode)
		return;

	char reason[kReasonSize] = {};
	++g_tick.resyncs;
	if (!g_shadows.Resync(surface, reason, kReasonSize))
		Fail("a copy from the game", reason);
}

void ResyncTargets(const DrawTargets& targets)
{
	Resync(targets.colour.Get());
	for (const ComRef<IDirect3DSurface9>& extra : targets.extraColours)
		Resync(extra.Get());
	Resync(targets.depth.Get());
}

void EnsureRoom()
{
	if (!g_fixed.IsFull() && !g_effect.IsFull() && !g_screen.IsFull())
		return;

	g_commands.WaitIdle();
	g_fixed.ReleaseUploads();
	g_effect.ReleaseUploads();
	g_screen.ReleaseUploads();
}

void NoteDrawnInto(Shadow* colour, Shadow* const* extraColours, UINT colourCount, Shadow* depth)
{
	if (colour != nullptr)
		g_shadows.NoteFirstUse(*colour, false);

	for (UINT i = 1; i < colourCount; ++i)
	{
		if (extraColours != nullptr && extraColours[i - 1] != nullptr)
			g_shadows.NoteFirstUse(*extraColours[i - 1], false);
	}

	if (depth != nullptr)
		g_shadows.NoteFirstUse(*depth, false);
}

bool PrepareTargets(const DrawTargets& targets, bool withDepth, Shadow*& colour, Shadow* (&extraColours)[kMostTargets - 1],
	UINT& colourCount, Shadow*& depth, char* reason)
{
	depth = nullptr;
	colourCount = targets.colourCount > 0 ? targets.colourCount : 1u;
	for (Shadow*& slot : extraColours)
		slot = nullptr;

	colour = g_shadows.Adopt(targets.colour.Get(), reason, kReasonSize);
	if (colour == nullptr)
		return false;

	for (UINT i = 1; i < colourCount; ++i)
	{
		if (!targets.extraColours[i - 1])
			continue;

		extraColours[i - 1] = g_shadows.Adopt(targets.extraColours[i - 1].Get(), reason, kReasonSize);
		if (extraColours[i - 1] == nullptr)
			return false;
	}

	if (withDepth)
	{
		depth = g_shadows.Adopt(targets.depth.Get(), reason, kReasonSize);
		if (depth == nullptr)
			return false;
	}

	EnsureRoom();
	g_shadows.Transition(*colour, D3D12_RESOURCE_STATE_RENDER_TARGET);
	for (UINT i = 1; i < colourCount; ++i)
	{
		if (extraColours[i - 1] != nullptr)
			g_shadows.Transition(*extraColours[i - 1], D3D12_RESOURCE_STATE_RENDER_TARGET);
	}
	if (depth != nullptr)
		g_shadows.Transition(*depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);

	return true;
}

void CheckAfter(IDirect3DSurface9* surface, const char* what)
{
	const int event = g_tick.events++;
	if (g_mode != FrameReplay::Mode::CheckEachEvent || surface == nullptr || g_tick.checksLogged >= kMostChecksLogged)
		return;

	char reason[kReasonSize] = {};
	Shadow* shadow = g_shadows.Adopt(surface, reason, kReasonSize);
	if (shadow == nullptr || shadow->depth)
		return;

	char leaf[64] = {};
	sprintf_s(leaf, "replay-check-%d-%d", g_totals.ticks, event);
	const bool firstLogged = g_tick.checksLogged == 0;
	const FrameReplay::TargetResult result = FrameReplay::CompareWithGame(g_on12.Get(), D3D9On12::Device(), g_commands, g_shadows,
		*shadow, firstLogged ? leaf : nullptr, reason, kReasonSize);
	if (!result.compared || result.diff.differing == 0)
		return;

	++g_tick.checksLogged;
	LOG("[FrameReplay] tick %d event %d (%s): target %p %ux%u differs in %u pixels (most %u) x %u..%u y %u..%u", g_totals.ticks, event,
		what, static_cast<void*>(surface), shadow->desc.Width, shadow->desc.Height, result.diff.differing, result.diff.mostDelta,
		result.diff.left, result.diff.right, result.diff.top, result.diff.bottom);
}

bool ReadTransposed(const void* effect, const char* name, float (&matrix)[kMatrixFloats])
{
	const void* parameter = EffectCalls::Parameter(effect, name);
	return parameter != nullptr && EffectCalls::TransposedMatrix(effect, parameter, matrix);
}

bool IsLive(FrameReplay::Mode mode)
{
	return mode == FrameReplay::Mode::Predict || mode == FrameReplay::Mode::PredictCheck;
}

FrameReplay::FrameCommands& Setup()
{
	return IsLive(g_mode) ? g_setup : g_commands;
}

float* FindInConstants(const void* effect, const char* name, float (&transposed)[kMatrixFloats])
{
	if (!ReadTransposed(effect, name, transposed))
		return nullptr;

	float* at = FrameReplay::FindTransposed(g_effect.LastVertexConstantSource(), g_effect.LastVertexConstants(), g_effect.LastVertexConstantBytes(),
		transposed);
	g_live.unmatched += at == nullptr ? 1 : 0;
	return at;
}

void NoteCandidate(const void* effect, UINT drawsBefore)
{
	if (!IsLive(g_mode) || effect == nullptr || g_effect.Draws() <= drawsBefore || g_effect.LastVertexConstants() == nullptr)
		return;

	if (g_mode != FrameReplay::Mode::PredictCheck && !g_wantProbe.load(std::memory_order_relaxed))
		return;

	Candidate candidate = {};
	candidate.worldAt = FindInConstants(effect, "g_mWorld", candidate.world);
	candidate.viewAt = FindInConstants(effect, "g_mView", candidate.view);
	if (candidate.worldAt != nullptr || candidate.viewAt != nullptr)
		g_candidates.push_back(candidate);
}

void LogMatrices(const char* what, const void* effect, const uint8_t* vertices, size_t vertexBytes, uint32_t stride)
{
	if (g_mode != FrameReplay::Mode::Matrices || effect == nullptr || g_matrixLines >= kMostMatrixLines)
		return;

	++g_matrixLines;
	float world[kMatrixFloats] = {};
	float view[kMatrixFloats] = {};
	const bool hasWorld = ReadTransposed(effect, "g_mWorld", world);
	const bool hasView = ReadTransposed(effect, "g_mView", view);
	float projection[kMatrixFloats] = {};
	ReadTransposed(effect, "g_mProj", projection);
	float left = FLT_MAX, right = -FLT_MAX, top = FLT_MAX, bottom = -FLT_MAX;
	const size_t count = stride != 0 ? vertexBytes / stride : 0;
	for (size_t index = 0; index < count; ++index)
	{
		const float* position = reinterpret_cast<const float*>(vertices + index * stride);
		left = position[0] < left ? position[0] : left;
		right = position[0] > right ? position[0] : right;
		top = position[1] < top ? position[1] : top;
		bottom = position[1] > bottom ? position[1] : bottom;
	}

	LOG("[FrameReplay] tick %d matrices %s: world %d t (%.5f %.5f %.5f) diag (%.6f %.6f %.6f) view %d t (%.5f %.5f %.5f) vrot (%.5f %.5f %.5f %.5f %.5f) proj (%.5f %.5f %.5f %.5f %.5f) vertices %u x %.1f..%.1f y %.1f..%.1f",
		g_totals.ticks, what, hasWorld ? 1 : 0, world[3], world[7], world[11], world[0], world[5], world[10], hasView ? 1 : 0, view[3], view[7],
		view[11], view[0], view[5], view[10], view[6], view[9], projection[0], projection[5], projection[10], projection[11], projection[14], static_cast<unsigned>(count), left, right, top,
		bottom);
}

void LogFighters()
{
	if (g_mode != FrameReplay::Mode::Matrices)
		return;

	void* fighters[2] = {};
	const int count = MemoryMap::EnumerateCharaSlots(fighters, 2, true);
	int x[2] = {};
	int y[2] = {};
	float scale = 0.0f;
	for (int side = 0; side < count; ++side)
		Camera::GetWorldPosition(fighters[side], x[side], y[side]);

	Camera::GetPositionScale(scale);
	LOG("[FrameReplay] tick %d matrices fighters %d (%d %d) (%d %d) scale %.6f", g_totals.ticks, count, x[0], y[0], x[1], y[1], scale);
}

ID3D12Resource* ResourceOf(const Shadow* shadow)
{
	return shadow != nullptr ? shadow->resource.Get() : nullptr;
}

// D3D9 binds the upscaled scene when the game sets its 720p layer, but the batch keeps the layer it was given.
void UseUpscaledScene(Batch2D::CapturedBatch& batch)
{
	IDirect3DBaseTexture9* upscaled = SceneUpscale::Replacement(batch.texture);
	if (upscaled == batch.texture || upscaled == nullptr)
		return;

	upscaled->AddRef();
	batch.texture->Release();
	batch.texture = upscaled;
}

void RecordFlush()
{
	++g_tick.batches;
	UseUpscaledScene(g_batch);
	if (g_flushRefusal != nullptr)
	{
		char what[96] = {};
		sprintf_s(what, "%s (fvf 0x%x stride %u blend %u primitives %u)", g_batch.techniqueName, g_batch.state.fvf, g_batch.stride,
			g_batch.state.blend, static_cast<unsigned>(g_batch.indices.size() / 3));
		Refuse(what, g_flushRefusal);
		ResyncTargets(g_flush);
		return;
	}

	if (g_flushColour == nullptr)
	{
		Fail(g_batch.techniqueName, g_flushFailure);
		return;
	}

	Shadow* colour = g_flushColour;
	Shadow* depth = g_flushDepth;
	char reason[kReasonSize] = {};
	NoteDrawnInto(colour, g_flushExtraColours, g_flushColourCount, depth);
	EnsureRoom();
	g_shadows.Transition(*colour, D3D12_RESOURCE_STATE_RENDER_TARGET);
	for (UINT i = 1; i < g_flushColourCount; ++i)
	{
		if (g_flushExtraColours[i - 1] != nullptr)
			g_shadows.Transition(*g_flushExtraColours[i - 1], D3D12_RESOURCE_STATE_RENDER_TARGET);
	}
	if (depth != nullptr)
		g_shadows.Transition(*depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);

	const Batch2D::BatchRenderers renderers = { g_fixed, g_effect, g_programs };
	const DXGI_FORMAT depthFormat = depth != nullptr ? Stage3D::DepthViewFormat(depth->resource->GetDesc().Format) : DXGI_FORMAT_UNKNOWN;
	Batch2D::BatchTarget target = {};
	target.colour = colour->resource.Get();
	target.colourCount = g_flushColourCount;
	for (UINT i = 1; i < g_flushColourCount; ++i)
		target.extraColours[i - 1] = ResourceOf(g_flushExtraColours[i - 1]);
	target.depth = ResourceOf(depth);
	target.depthFormat = depthFormat;
	LabelNext(g_batch.techniqueName, colour);
	LogMatrices(g_batch.techniqueName, g_batch.effect, g_batch.vertices.data(), g_batch.vertices.size(), g_batch.stride);
	const UINT drawsBefore = g_effect.Draws();
	if (Batch2D::RecordBatch(renderers, g_commands.List(), target, g_textures, g_registers, g_batch, reason, kReasonSize))
	{
		++g_tick.recorded;
		NoteCandidate(g_batch.effect, drawsBefore);
		CheckAfter(g_flush.colour.Get(), g_batch.techniqueName);
		return;
	}

	Refuse(g_batch.techniqueName, reason);
	ResyncTargets(g_flush);
}

// The stage detail copies the scene layer and redraws the stage from inside the flush, after its one draw.
void RecordFlushThatDrew()
{
	if (!g_inFlush || !g_flushDrew || g_flushRecorded)
		return;

	g_flushRecorded = true;
	RecordFlush();
}

// Adopted after the game's flush, the copy already held the game's draw and a blended batch landed on it twice.
void AdoptFlushTargets()
{
	g_flushColour = nullptr;
	for (Shadow*& slot : g_flushExtraColours)
		slot = nullptr;
	g_flushColourCount = 1;
	g_flushDepth = nullptr;
	if (g_flushRefusal != nullptr)
		return;

	const bool withDepth = g_flush.depth && g_batch.depthState.DepthEnable != FALSE;
	Shadow* colour = nullptr;
	Shadow* extraColours[kMostTargets - 1] = {};
	UINT colourCount = 1;
	Shadow* depth = nullptr;
	if (PrepareTargets(g_flush, withDepth, colour, extraColours, colourCount, depth, g_flushFailure))
	{
		g_flushColour = colour;
		for (UINT i = 0; i < kMostTargets - 1; ++i)
			g_flushExtraColours[i] = extraColours[i];
		g_flushColourCount = colourCount;
		g_flushDepth = depth;
	}
}

class Observer : public BatchHooks::IObserver
{
public:
	void BeforeFlush(const BatchHooks::Batch& batch) override
	{
		IDirect3DDevice9* device = SpriteBatcher::Device();
		if (!g_recording || device == nullptr)
			return;

		if (batch.primitives == 0)
		{
			++g_tick.emptyBatches;
			return;
		}

		g_inFlush = true;
		g_flushDrew = false;
		g_flushRecorded = false;
		g_registers.Clear();
		g_flushRefusal = Batch2D::RefusalOf(Batch2D::CandidateOf(batch, Batch2D::ReplayScope::All));
		Batch2D::CaptureBatch(device, batch, g_batch);
		ReadTargets(device, g_flush);
		AdoptFlushTargets();
	}

	void AfterFlush(const BatchHooks::Batch&) override
	{
		if (!g_inFlush)
			return;

		g_inFlush = false;
		if (!g_flushRecorded)
			RecordFlush();

		Batch2D::ReleaseBatch(g_batch);
		ResetTargets(g_flush);
		g_flushColour = nullptr;
		g_flushDepth = nullptr;
	}
};

Observer g_observer;

void ClearColourTarget(IDirect3DSurface9* surface, D3DCOLOR colour, const D3D12_RECT* areas, uint32_t count)
{
	char reason[kReasonSize] = {};
	Shadow* shadow = g_shadows.Adopt(surface, reason, kReasonSize);
	if (shadow == nullptr)
	{
		Fail("a clear", reason);
		return;
	}

	ID3D12GraphicsCommandList* const list = g_commands.List();
	if (list == nullptr)
	{
		Fail("a clear", "no command list");
		return;
	}

	g_shadows.NoteFirstUse(*shadow, FrameReplay::AreasCoverWhole(areas, count, shadow->desc.Width, shadow->desc.Height));
	g_shadows.Transition(*shadow, D3D12_RESOURCE_STATE_RENDER_TARGET);
	LabelNext("clear", shadow);
	const D3D12_CPU_DESCRIPTOR_HANDLE view = g_targetHeap->GetCPUDescriptorHandleForHeapStart();
	D3D9On12::Device()->CreateRenderTargetView(shadow->resource.Get(), nullptr, view);
	float rgba[4] = {};
	FrameReplay::ClearColour(colour, rgba);
	const Batch2D::ClockedRecord clocked(Clock(), list);
	list->ClearRenderTargetView(view, rgba, count, areas);
}

void ClearDepthTarget(IDirect3DSurface9* surface, DWORD flags, float z, DWORD stencil, const D3D12_RECT* areas, uint32_t count)
{
	char reason[kReasonSize] = {};
	Shadow* shadow = g_shadows.Adopt(surface, reason, kReasonSize);
	if (shadow == nullptr)
	{
		Fail("a depth clear", reason);
		return;
	}

	ID3D12GraphicsCommandList* const list = g_commands.List();
	if (list == nullptr)
	{
		Fail("a depth clear", "no command list");
		return;
	}

	const D3D12_RESOURCE_DESC desc = shadow->resource->GetDesc();
	D3D12_DEPTH_STENCIL_VIEW_DESC viewDesc = {};
	viewDesc.Format = Stage3D::DepthViewFormat(desc.Format);
	viewDesc.ViewDimension = desc.SampleDesc.Count > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
	const bool hasStencil = viewDesc.Format == DXGI_FORMAT_D24_UNORM_S8_UINT ||
		viewDesc.Format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
	const DWORD neededClears = hasStencil ? kDepthClears : D3DCLEAR_ZBUFFER;
	const bool everything = (flags & neededClears) == neededClears;
	g_shadows.NoteFirstUse(*shadow, everything && FrameReplay::AreasCoverWhole(areas, count, shadow->desc.Width, shadow->desc.Height));
	g_shadows.Transition(*shadow, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	LabelNext("depth clear", shadow);
	const D3D12_CPU_DESCRIPTOR_HANDLE view = g_depthHeap->GetCPUDescriptorHandleForHeapStart();
	D3D9On12::Device()->CreateDepthStencilView(shadow->resource.Get(), &viewDesc, view);

	D3D12_CLEAR_FLAGS clearFlags = static_cast<D3D12_CLEAR_FLAGS>(0);
	clearFlags |= (flags & D3DCLEAR_ZBUFFER) != 0 ? D3D12_CLEAR_FLAG_DEPTH : static_cast<D3D12_CLEAR_FLAGS>(0);
	clearFlags |= (flags & D3DCLEAR_STENCIL) != 0 ? D3D12_CLEAR_FLAG_STENCIL : static_cast<D3D12_CLEAR_FLAGS>(0);
	const Batch2D::ClockedRecord clocked(Clock(), list);
	list->ClearDepthStencilView(view, clearFlags, z, static_cast<UINT8>(stencil), count, areas);
}

FrameReplay::SurfaceShape ShapeOf(const D3DSURFACE_DESC& desc)
{
	const uint32_t samples = desc.MultiSampleType == D3DMULTISAMPLE_NONE ? 1 : static_cast<uint32_t>(desc.MultiSampleType);
	return { desc.Width, desc.Height, static_cast<uint32_t>(desc.Format), samples };
}

void RecordCopy(IDirect3DSurface9* source, IDirect3DSurface9* destination, FrameReplay::CopyKind kind)
{
	char reason[kReasonSize] = {};
	Shadow* from = g_shadows.Adopt(source, reason, kReasonSize);
	Shadow* to = from != nullptr ? g_shadows.Adopt(destination, reason, kReasonSize) : nullptr;
	if (to == nullptr)
	{
		Fail("a StretchRect", reason);
		return;
	}

	ID3D12GraphicsCommandList* list = g_commands.List();
	if (list == nullptr)
	{
		Fail("a StretchRect", "no command list");
		return;
	}

	g_shadows.NoteFirstUse(*from, false);
	g_shadows.NoteFirstUse(*to, true);
	LabelNext(kind == FrameReplay::CopyKind::Copy ? "copy" : "resolve", to);
	if (kind == FrameReplay::CopyKind::Copy)
	{
		g_shadows.Transition(*from, D3D12_RESOURCE_STATE_COPY_SOURCE);
		g_shadows.Transition(*to, D3D12_RESOURCE_STATE_COPY_DEST);
		const Batch2D::ClockedRecord clocked(Clock(), list);
		list->CopyResource(to->resource.Get(), from->resource.Get());
		return;
	}

	g_shadows.Transition(*from, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
	g_shadows.Transition(*to, D3D12_RESOURCE_STATE_RESOLVE_DEST);
	const Batch2D::ClockedRecord clocked(Clock(), list);
	list->ResolveSubresource(to->resource.Get(), 0, from->resource.Get(), 0, to->resource->GetDesc().Format);
}

void LogOther(const void* caller)
{
	if (g_othersLogged++ >= kMostOthersLogged)
		return;

	const uintptr_t address = reinterpret_cast<uintptr_t>(caller);
	LOG("[FrameReplay] tick %d: a draw outside the batcher and any effect pass, caller %s (game RVA 0x%x)", g_totals.ticks,
		ModuleNameOf(caller).c_str(), static_cast<unsigned>(address - GetGameBaseAddress()));
}

void CompareTargets()
{
	ID3D12Device* device = D3D9On12::Device();
	for (const std::unique_ptr<Shadow>& shadow : g_shadows.All())
	{
		if (shadow->depth)
			continue;

		char leaf[64] = {};
		char reason[kReasonSize] = {};
		sprintf_s(leaf, "replay-frame-%d-%p", g_totals.ticks, static_cast<void*>(shadow->surface.Get()));
		const FrameReplay::TargetResult result = FrameReplay::CompareWithGame(g_on12.Get(), device, g_commands, g_shadows, *shadow,
			g_totals.differing < kMostDifferingBitmaps ? leaf : nullptr, reason, kReasonSize);

		++g_totals.targets;
		if (!result.compared)
		{
			++g_totals.uncompared;
			LOG("[FrameReplay] tick %d: target %p %ux%u format %d not compared: %s", g_totals.ticks,
				static_cast<void*>(shadow->surface.Get()), shadow->desc.Width, shadow->desc.Height, static_cast<int>(shadow->desc.Format),
				reason);
			continue;
		}

		const Batch2D::DiffResult& diff = result.diff;
		g_totals.identical += diff.differing == 0 ? 1 : 0;
		g_totals.differing += diff.differing != 0 ? 1 : 0;
		g_totals.worstPixels = diff.differing > g_totals.worstPixels ? diff.differing : g_totals.worstPixels;
		g_totals.worstDelta = diff.mostDelta > g_totals.worstDelta ? diff.mostDelta : g_totals.worstDelta;
		LOG("[FrameReplay] tick %d: target %p %ux%u format %d samples %d levels %u usage 0x%lx: %u pixels differ (most %u) x %u..%u y %u..%u",
			g_totals.ticks, static_cast<void*>(shadow->surface.Get()), shadow->desc.Width, shadow->desc.Height,
			static_cast<int>(shadow->desc.Format), static_cast<int>(shadow->desc.MultiSampleType), shadow->resource->GetDesc().MipLevels,
			shadow->desc.Usage, diff.differing, diff.mostDelta, diff.left, diff.right, diff.top, diff.bottom);
	}
}

void RecordTickCost()
{
	const bool warm = g_totals.ticks >= kWarmUpTicks;
	g_warmUpLabels.Reset();
	const FrameReplay::TickCost cost = g_clock.Read(warm ? g_labels : g_warmUpLabels);
	const int pipeline = static_cast<int>(Batch2D::RecordPhase::Pipeline);
	const int upload = static_cast<int>(Batch2D::RecordPhase::Upload);
	const int commands = static_cast<int>(Batch2D::RecordPhase::Commands);
	LOG("[FrameReplay] tick %d: %d draws timed, cpu %.3f ms (pipelines %.3f, uploads %.3f, commands %.3f), gpu %.3f ms in draws, %.3f ms first to last",
		g_totals.ticks, cost.draws, FrameReplay::CpuMilliseconds(cost), cost.cpu[pipeline], cost.cpu[upload], cost.cpu[commands], cost.gpuDraws,
		cost.gpuSpan);
	if (warm)
		g_costs.Add(cost);
}

void AddTickTotals()
{
	g_totals.recorded += g_tick.recorded;
	g_totals.refused += g_tick.refused;
	g_totals.resyncs += g_tick.resyncs;
	g_totals.failures += g_tick.failures;
	++g_totals.ticks;
	--g_ticksLeft;
}

void LogGeometryUploads()
{
	const FrameReplay::GeometrySpent spent = g_geometry.TakeSpent();
	if (spent.uploads == 0)
		return;

	LOG("[FrameReplay] tick %d: %d stage buffers moved to the GPU, %.2f MB, %d resident", g_totals.ticks, spent.uploads,
		spent.bytes / 1048576.0, g_geometry.ResidentCount());
}

void LogUploads()
{
	LogGeometryUploads();
	const FrameReplay::UploadSpent spent = g_textures.TakeSpent();
	if (spent.uploads == 0)
		return;

	LARGE_INTEGER frequency = {};
	QueryPerformanceFrequency(&frequency);
	LOG_DEBUG("[FrameReplay] tick %d: %d textures uploaded, %.2f Mtexels, %.3f ms, %d resident", g_totals.ticks, spent.uploads, spent.texels / 1e6,
		spent.ticks * 1000.0 / frequency.QuadPart, g_textures.ResidentCount());
}


void ResolveSites(int slot)
{
	const FrameList::WorldTags& tags = FrameListProbe::Tags();
	FrameReplay::MatrixSites& sites = g_slots.Sites(slot);
	for (const Candidate& candidate : g_candidates)
	{
		FrameList::WorldStep step = {};
		if (candidate.worldAt != nullptr && tags.StepOfWorld(candidate.world, step))
			sites.Add(candidate.worldAt, step);

		if (candidate.viewAt != nullptr && tags.StepOfView(candidate.view, step))
			sites.Add(candidate.viewAt, step);
	}

	g_live.candidates += static_cast<int>(g_candidates.size());
	g_live.sites += sites.Count();
	g_live.moving += sites.Moving();
}

Shadow* BackBufferShadow()
{
	IDirect3DDevice9* device = SpriteBatcher::Device();
	if (device == nullptr)
		device = g_nativeDevice;

	ComRef<IDirect3DSurface9> backBuffer;
	if (device == nullptr || FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, backBuffer.Out())))
		return nullptr;

	Shadow* found = g_shadows.Find(backBuffer.Get());
	if (found == nullptr && g_nativeMode)
	{
		char reason[kReasonSize] = {};
		found = g_shadows.Adopt(backBuffer.Get(), reason, kReasonSize);
	}

	return found;
}

Batch2D::DiffResult ComparePicture(Shadow& picture, const char* what, uint32_t serial)
{
	char leaf[64] = {};
	char reason[kReasonSize] = {};
	sprintf_s(leaf, "predict-%u-%s", serial, what);
	const bool withBitmap = serial >= kFirstCheckBitmap && serial < kFirstCheckBitmap + kMostCheckBitmaps;
	const FrameReplay::TargetResult result = FrameReplay::CompareWithGame(g_on12.Get(), D3D9On12::Device(), g_commands, g_shadows,
		picture, withBitmap ? leaf : nullptr, reason, kReasonSize);
	g_shadows.RestAll();
	g_commands.Flush();
	return result.diff;
}

double PerPixel(uint64_t total, const Shadow& picture)
{
	return static_cast<double>(total) / (static_cast<double>(picture.desc.Width) * picture.desc.Height);
}

void CopyKept(ID3D12GraphicsCommandList* list, const std::vector<FrameReplay::KeptTarget>& kept, bool save)
{
	for (const FrameReplay::KeptTarget& target : kept)
	{
		ID3D12Resource* from = save ? target.target : target.scratch;
		ID3D12Resource* to = save ? target.scratch : target.target;
		const D3D12_RESOURCE_BARRIER before[] = { Transition(from, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE),
			Transition(to, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST) };
		const D3D12_RESOURCE_BARRIER after[] = { Transition(from, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON),
			Transition(to, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON) };
		list->ResourceBarrier(2, before);
		list->CopyResource(to, from);
		list->ResourceBarrier(2, after);
	}
}

void LogKept(const std::vector<FrameReplay::KeptTarget>& kept)
{
	if (static_cast<int>(kept.size()) == g_live.keptTargets)
		return;

	g_live.keptTargets = static_cast<int>(kept.size());
	LOG_DEBUG("[FrameReplay] %d targets keep content from one tick to the next; predicted runs save and restore them", g_live.keptTargets);
	for (const FrameReplay::KeptTarget& target : kept)
	{
		const D3D12_RESOURCE_DESC desc = target.target->GetDesc();
		LOG_DEBUG("[FrameReplay]   %llux%u format %d samples %u", desc.Width, desc.Height, static_cast<int>(desc.Format), desc.SampleDesc.Count);
	}
}

// The game blends some post-processing targets with their previous tick, so a predicted run must not leave its content behind in them.
bool PrepareKept(int slot)
{
	std::vector<FrameReplay::KeptTarget> kept;
	for (const std::unique_ptr<Shadow>& shadow : g_shadows.All())
	{
		if (g_shadows.IsKeptThisTick(*shadow) && g_shadows.PrepareScratch(*shadow))
			kept.push_back({ shadow->resource.Get(), shadow->scratch.Get() });
	}

	ID3D12GraphicsCommandList* list = g_slots.BeginSave(slot);
	if (list == nullptr)
		return false;

	CopyKept(list, kept, true);
	LogKept(kept);
	return g_slots.EndSave(slot, std::move(kept));
}

void CheckPrediction(Shadow& picture, uint32_t serial)
{
	const Batch2D::DiffResult replay = ComparePicture(picture, "replay", serial);
	if (g_lastSlot == kNoSlot || g_lastSerial + 1 != serial)
		return;

	FrameReplay::MatrixSites& sites = g_slots.Sites(g_lastSlot);
	g_slots.RunSaved(g_lastSlot);
	const Batch2D::DiffResult hold = ComparePicture(picture, "hold", serial);
	sites.Place(kOneTickAhead);
	g_slots.Run(g_lastSlot);
	const Batch2D::DiffResult predicted = ComparePicture(picture, "ahead", serial);
	sites.Place(0.0f);
	CopyKept(g_commands.List(), g_slots.Kept(g_lastSlot), false);
	g_commands.Flush();

	++g_live.checks;
	g_live.replayPixels += replay.differing;
	g_live.holdPixels += hold.differing;
	g_live.predictedPixels += predicted.differing;
	g_live.holdError += PerPixel(hold.totalDelta, picture);
	g_live.predictedError += PerPixel(predicted.totalDelta, picture);
	LOG("[FrameReplay] predict check %u: replay %u pixels differ; against the real next tick, holding differs in %u pixels (%.3f a pixel), the prediction in %u (%.3f a pixel); %d sites, %d moving",
		serial, replay.differing, hold.differing, PerPixel(hold.totalDelta, picture), predicted.differing, PerPixel(predicted.totalDelta, picture),
		sites.Count(), sites.Moving());
}

void PublishProgram(int slot, bool intact)
{
	g_pictureClean = false;
	const bool clean = intact && !g_tainted && g_tick.failures == 0;
	Shadow* picture = clean ? BackBufferShadow() : nullptr;
	if (picture == nullptr || !PrepareKept(slot))
	{
		g_slots.Cancel();
		g_live.broken += intact ? 0 : 1;
		g_live.tainted += intact && g_tainted ? 1 : 0;
		g_live.noPicture += clean ? 1 : 0;
		return;
	}

	ResolveSites(slot);
	const uint32_t serial = ++g_live.serial;
	if (g_mode == FrameReplay::Mode::PredictCheck)
		CheckPrediction(*picture, serial);

	g_slots.Publish(serial, picture->resource.Get());
	++g_live.published;
	g_lastSlot = slot;
	g_lastSerial = serial;
	g_pictureSerial = serial;
	g_lastPicture = ComRef<ID3D12Resource>::Share(picture->resource.Get());
	g_pictureClean = true;
}

// A broken program runs at once, so the texture uploads it reads have to reach the queue before it.
class SetupFirstRunner : public FrameReplay::IProgramRunner
{
public:
	void RunFragment(ID3D12GraphicsCommandList* program) override
	{
		g_setup.Flush();
		g_slots.RunFragment(program);
	}
};

SetupFirstRunner g_fragmentRunner;

void OpenProgram()
{
	if (!IsLive(g_mode))
		return;

	g_candidates.clear();
	g_tainted = false;
	g_taintedByMod = false;
	const int slot = g_slots.BeginWrite();
	const int memory = slot != kNoSlot ? slot : kSpareMemory;
	g_live.noSlot += slot == kNoSlot ? 1 : 0;
	g_fixed.SelectMemory(memory);
	g_effect.SelectMemory(memory);
	g_screen.SelectMemory(memory);
	g_fixed.ReleaseUploads();
	g_effect.ReleaseUploads();
	g_screen.ReleaseUploads();
	if (slot == kNoSlot)
		return;

	g_textures.KeepAliveIn(&g_slots.Keep(slot));
	g_geometry.KeepAliveIn(&g_slots.Keep(slot));
	g_commands.BeginProgram(g_slots.List(slot), &g_fragmentRunner);
}

// Programs still in a slot may draw into a forgotten shadow, so its resources live until every used slot turns over.
void KeepUntilSlotsTurnOver(const Shadow& shadow)
{
	for (int slot = 0; slot < FrameReplay::ProgramSlots::kSlots; ++slot)
	{
		if (!g_slots.IsSlotUsed(slot))
			continue;

		g_slots.Keep(slot).push_back(ComRef<ID3D12Resource>::Share(shadow.resource.Get()));
		if (shadow.scratch)
			g_slots.Keep(slot).push_back(ComRef<ID3D12Resource>::Share(shadow.scratch.Get()));
	}
}

void TendShadows()
{
	if (g_totals.ticks % kShadowCountEvery != 0)
		return;

	for (const std::unique_ptr<Shadow>& shadow : g_shadows.TakeDropped(kShadowIdleTicks))
	{
		KeepUntilSlotsTurnOver(*shadow);
		++g_live.forgottenShadows;
	}

	g_live.shadows = static_cast<int>(g_shadows.All().size());
	g_live.droppedShadows = g_shadows.CountDroppedByGame();
}

void LogLive()
{
	if (g_totals.ticks % kLiveReportEvery != 0)
		return;

	LOG("[FrameReplay] %s", FrameReplay::Report().c_str());
	LOG("[Presenter] %s", Presenter::StatsText().c_str());
}

template <typename T>
void KeepMost(T& most, T value)
{
	most = value > most ? value : most;
}

void NoteMemoryUse()
{
	KeepMost(g_live.mostEffectDraws, g_effect.Draws());
	KeepMost(g_live.mostFixedDraws, g_fixed.Draws());
	KeepMost(g_live.mostEffectBytes, g_effect.UploadUsed());
	KeepMost(g_live.mostFixedBytes, g_fixed.UploadUsed());
}

// Running every program once just to bring the shadows to the tick's end kept the GPU busy enough to halve the frame rate; only
// the targets read before they are overwritten need it, and the game has already drawn them.
void RefreshKept()
{
	char reason[kReasonSize] = {};
	if (!g_shadows.RefreshKept(reason, kReasonSize))
		Fail("a copy from the game", reason);
}

ID3D12Resource* EnsurePresentedCopy(ID3D12Resource* source)
{
	if (source == nullptr)
		return nullptr;

	const D3D12_RESOURCE_DESC srcDesc = source->GetDesc();
	if (g_presentedCopy)
	{
		const D3D12_RESOURCE_DESC cur = g_presentedCopy->GetDesc();
		if (cur.Width == srcDesc.Width && cur.Height == srcDesc.Height && cur.Format == srcDesc.Format &&
			cur.SampleDesc.Count == srcDesc.SampleDesc.Count)
		{
			return g_presentedCopy.Get();
		}
		g_presentedCopy.Reset();
	}

	D3D12_RESOURCE_DESC copyDesc = srcDesc;
	copyDesc.Alignment = 0;
	copyDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
	if (FAILED(D3D9On12::Device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &copyDesc,
			D3D12_RESOURCE_STATE_COMMON, nullptr, __uuidof(ID3D12Resource), g_presentedCopy.OutVoid())))
	{
		return nullptr;
	}

	return g_presentedCopy.Get();
}

void CloseLiveTick()
{
	NoteMemoryUse();
	g_shadows.RestAll();
	const int slot = g_slots.Writing();
	const bool intact = g_commands.EndProgram() && slot != kNoSlot && g_slots.Close(slot);
	const UINT64 setupFence = g_setup.Flush();
	const bool isolatePicture = g_nativeMode && g_wantProbe.load(std::memory_order_acquire);

	if (isolatePicture)
		AcquireSRWLockExclusive(&g_queueLock);

	if (!intact)
		g_commands.WaitIdle();
	else if (g_mode == FrameReplay::Mode::PredictCheck || g_nativeMode)
		g_slots.Run(slot);
	else
		RefreshKept();

	if (g_nativeMode)
	{
		if (Shadow* picture = BackBufferShadow())
		{
			if (isolatePicture)
			{
				ID3D12Resource* const snapshot = EnsurePresentedCopy(picture->resource.Get());
				ID3D12GraphicsCommandList* const copyList = snapshot != nullptr ? g_setup.List() : nullptr;
				if (copyList != nullptr)
				{
					const D3D12_RESOURCE_BARRIER before[] = {
						Transition(picture->resource.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE),
						Transition(snapshot, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST)
					};
					const D3D12_RESOURCE_BARRIER after[] = {
						Transition(picture->resource.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON),
						Transition(snapshot, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON)
					};
					copyList->ResourceBarrier(2, before);
					copyList->CopyResource(snapshot, picture->resource.Get());
					copyList->ResourceBarrier(2, after);
					g_setup.Flush();
					g_lastPicture = ComRef<ID3D12Resource>::Share(snapshot);
				}
				else
				{
					g_lastPicture = ComRef<ID3D12Resource>::Share(picture->resource.Get());
				}
			}
			else
			{
				g_lastPicture = ComRef<ID3D12Resource>::Share(picture->resource.Get());
			}
		}
	}

	if (isolatePicture)
		ReleaseSRWLockExclusive(&g_queueLock);

	g_textures.KeepAliveIn(nullptr);
	g_geometry.KeepAliveIn(nullptr);
	g_textures.Submitted(setupFence);
	g_geometry.Submitted(setupFence);
	LogUploads();
	g_textures.EndTick(g_setup.Fence()->GetCompletedValue());
	g_geometry.EndTick(g_setup.Fence()->GetCompletedValue());
	g_modEffectsBlock = g_taintedByMod;
	if (slot != kNoSlot)
		PublishProgram(slot, intact);

	AddTickTotals();
	TendShadows();
	LogLive();
}

class Predictor : public IPicturePredictor
{
public:
	bool Create(ID3D12Device* device)
	{
		if (m_event == nullptr)
			m_event = CreateEventA(nullptr, FALSE, FALSE, nullptr);

		m_lastSubmitted = 0;
		return m_event != nullptr && m_copies.Create(device);
	}

	void Release()
	{
		m_copies.Release();
		m_lastSubmitted = 0;
	}

	uint32_t PictureSerial() override
	{
		return g_pictureClean ? g_pictureSerial : 0;
	}

	bool Predict(uint32_t shownSerial, float ahead, ID3D12Resource* target) override
	{
		if (m_lastSubmitted != 0 && m_copies.Completed() < m_lastSubmitted)
			return false;

		uint32_t serial = 0;
		const int slot = g_slots.TakeLatest(serial);
		ID3D12Resource* picture = slot != kNoSlot ? g_slots.Picture(slot) : nullptr;
		if (picture == nullptr || shownSerial == 0 || serial != shownSerial)
			return false;

		g_slots.WaitForGame(slot, m_event);
		g_slots.Sites(slot).Place(ahead);
		ID3D12GraphicsCommandList* list = m_copies.Begin();
		if (list == nullptr)
			return false;

		CopyPicture(list, picture, target);
		CopyKept(list, g_slots.Kept(slot), false);
		ID3D12CommandList* const program[] = { g_slots.Save(slot), g_slots.List(slot) };
		AcquireSRWLockExclusive(&g_queueLock);
		const UINT64 value = m_copies.SubmitAfter(D3D9On12::Queue(), program, 2);
		ReleaseSRWLockExclusive(&g_queueLock);
		if (value != 0)
		{
			m_lastSubmitted = value;
			g_slots.NoteRenderUse(slot, m_copies.Fence(), value);
		}
		return value != 0;
	}

private:
	static void CopyPicture(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, ID3D12Resource* target)
	{
		const bool multisampled = picture->GetDesc().SampleDesc.Count > 1;
		const D3D12_RESOURCE_STATES read = multisampled ? D3D12_RESOURCE_STATE_RESOLVE_SOURCE : D3D12_RESOURCE_STATE_COPY_SOURCE;
		const D3D12_RESOURCE_STATES write = multisampled ? D3D12_RESOURCE_STATE_RESOLVE_DEST : D3D12_RESOURCE_STATE_COPY_DEST;
		const D3D12_RESOURCE_BARRIER before[] = { Transition(picture, D3D12_RESOURCE_STATE_COMMON, read),
			Transition(target, D3D12_RESOURCE_STATE_PRESENT, write) };
		const D3D12_RESOURCE_BARRIER after[] = { Transition(picture, read, D3D12_RESOURCE_STATE_COMMON),
			Transition(target, write, D3D12_RESOURCE_STATE_PRESENT) };
		list->ResourceBarrier(2, before);
		if (multisampled)
			list->ResolveSubresource(target, 0, picture, 0, target->GetDesc().Format);
		else
			list->CopyResource(target, picture);

		list->ResourceBarrier(2, after);
	}

	CommandRing m_copies;
	HANDLE m_event = nullptr;
	UINT64 m_lastSubmitted = 0;
};

Predictor g_predictor;

void StopLive()
{
	Presenter::SetPredictor(nullptr, 0);
	g_slots.Release();
	g_predictor.Release();
	g_setup.WaitIdle();
	g_textures.KeepAliveIn(nullptr);
	g_geometry.KeepAliveIn(nullptr);
	if (g_startedProbe)
		FrameListProbe::Stop();

	g_startedProbe = false;
	g_fixed.SelectMemory(0);
	g_effect.SelectMemory(0);
	g_screen.SelectMemory(0);
}

bool StartLive()
{
	ID3D12Device* device = D3D9On12::Device();
	if (!g_setup.Create(device, D3D9On12::Queue()) || !g_slots.Create(device, D3D9On12::Queue()))
	{
		sprintf_s(g_status, "the program slots could not be created");
		return false;
	}

	g_live = {};
	g_lastSlot = kNoSlot;
	g_lastSerial = 0;
	g_pictureClean = false;
	g_wantProbe.store(!g_nativeMode, std::memory_order_release);
	g_startedProbe = !g_nativeMode && !FrameListProbe::IsRecording() && FrameListProbe::Start();
	return true;
}

void CloseTick()
{
	g_recording = false;
	if (IsLive(g_mode))
	{
		CloseLiveTick();
		return;
	}

	LogFighters();
	if (IsTimed(g_mode))
		g_clock.Resolve(g_commands.List());

	g_commands.WaitIdle();
	if (IsTimed(g_mode))
		RecordTickCost();
	else
		CompareTargets();

	const UINT64 flushed = g_commands.Flush();
	g_textures.Submitted(flushed);
	g_geometry.Submitted(flushed);
	g_commands.WaitIdle();
	LogUploads();
	g_textures.EndTick(g_commands.Fence()->GetCompletedValue());
	g_geometry.EndTick(g_commands.Fence()->GetCompletedValue());
	if (!KeepsShadows(g_mode))
		g_shadows.Clear();

	g_fixed.ReleaseUploads();
	g_effect.ReleaseUploads();
	g_screen.ReleaseUploads();

	LOG("[FrameReplay] tick %d: %d batches (%d empty), %d pass draws, %d other draws, %d clears, %d copies | %d recorded, %d refused, %d copied from the game, %d failed",
		g_totals.ticks, g_tick.batches, g_tick.emptyBatches, g_tick.passDraws, g_tick.otherDraws, g_tick.clears, g_tick.copies, g_tick.recorded, g_tick.refused,
		g_tick.resyncs, g_tick.failures);
	AddTickTotals();
}

void LabelPassDraw(const Shadow* colour)
{
	if (g_mode != FrameReplay::Mode::Timed)
		return;

	const EffectPasses::Pass pass = EffectPasses::Current();
	char technique[48] = {};
	char what[64] = {};
	EffectCalls::TechniqueName(pass.effect, pass.technique, technique, sizeof(technique));
	sprintf_s(what, "pass %s", technique);
	LabelNext(what, colour);
}

bool IsForeign(const void* caller)
{
	return !IsAddressInGameModule(reinterpret_cast<uintptr_t>(caller));
}

// The Steam overlay draws its counter into the back buffer before the mod's Present runs; copied back, it hid the back buffer's comparison.
// Steam's frame counter draws into the back buffer every frame while it is on, so refusing those ticks would leave nothing to predict; the
// predicted pictures only miss the counter.
HMODULE ModuleOf(const void* address)
{
	HMODULE module = nullptr;
	const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
	return GetModuleHandleExA(flags, static_cast<LPCSTR>(address), &module) ? module : nullptr;
}

void TaintUnlessSteamOverlay(const void* caller)
{
	const HMODULE module = ModuleOf(caller);
	if (module != nullptr && module == GetModuleHandleA(kSteamOverlay))
	{
		++g_live.steamDraws;
		return;
	}

	g_tainted = true;
	g_taintedByMod = g_taintedByMod || (module != nullptr && module == ModuleOf(&g_tainted));
	g_pictureClean = false;
}

bool ClosedBeforeForeignDraw(const void* caller)
{
	if (!IsForeign(caller))
		return false;

	if (!g_foreignLogged)
	{
		g_foreignLogged = true;
		const uintptr_t base = reinterpret_cast<uintptr_t>(ModuleOf(caller));
		LOG("[FrameReplay] the tick closes before a draw from %s+0x%x", ModuleNameOf(caller).c_str(),
			static_cast<unsigned>(reinterpret_cast<uintptr_t>(caller) - base));
	}

	if (IsLive(g_mode))
	{
		TaintUnlessSteamOverlay(caller);
		return true;
	}

	CloseTick();
	return true;
}

void EnsureEffectPassesInstalled()
{
	if (g_effectPassesReady)
		return;

	char status[160] = {};
	if (EffectPasses::Install(status, sizeof(status)))
	{
		EffectPasses::Watch(true);
		g_effectPassesReady = true;
	}
}

void OpenTick()
{
	EnsureEffectPassesInstalled();
	if (g_nativeMode)
	{
		const bool wantProbe = g_wantProbe.load(std::memory_order_acquire);
		if (wantProbe && !FrameListProbe::IsRecording())
			g_startedProbe = FrameListProbe::Start();
		else if (!wantProbe && g_startedProbe)
		{
			FrameListProbe::Stop();
			g_startedProbe = false;
		}
	}
	g_tick = {};
	g_textures.BeginTick(static_cast<uint32_t>(g_totals.ticks));
	g_geometry.BeginTick(static_cast<uint32_t>(g_totals.ticks));
	g_shadows.BeginTick();
	OpenProgram();
	g_recording = true;
}

bool EnsureRenderer()
{
	if (g_rendererReady)
		return true;

	ID3D12Device* device = D3D9On12::Device();
	if (!D3D9On12::IsRunning() || !g_commands.Create(device, D3D9On12::Queue()))
	{
		sprintf_s(g_status, "the game is not running on D3D9On12 ([Video] Renderer = d3d9on12 or d3d12)");
		return false;
	}

	const D3D12_DESCRIPTOR_HEAP_DESC targetHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	const D3D12_DESCRIPTOR_HEAP_DESC depthHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	if (FAILED(device->CreateDescriptorHeap(&targetHeap, __uuidof(ID3D12DescriptorHeap), g_targetHeap.OutVoid())) ||
		FAILED(device->CreateDescriptorHeap(&depthHeap, __uuidof(ID3D12DescriptorHeap), g_depthHeap.OutVoid())))
	{
		sprintf_s(g_status, "the clear descriptor heaps could not be created");
		return false;
	}

	if (!g_clock.Create(device, D3D9On12::Queue()))
	{
		sprintf_s(g_status, "the timestamp queries could not be created");
		return false;
	}

	g_rendererReady = g_fixed.Create(device, g_status, sizeof(g_status)) && g_effect.Create(device, g_status, sizeof(g_status)) &&
		g_screen.Create(device, g_status, sizeof(g_status));
	return g_rendererReady;
}

void LogLabelCosts()
{
	const int ticks = g_costs.Ticks();
	if (g_labels.Count() == 0 || ticks == 0)
		return;

	g_labels.SortByCost();
	for (int index = 0; index < g_labels.Count() && index < kMostLabelsLogged; ++index)
	{
		const FrameReplay::LabelCost& cost = g_labels.At(index);
		LOG("[FrameReplay] gpu %.3f ms a tick in %.1f draws: %s", cost.milliseconds / ticks, static_cast<double>(cost.draws) / ticks, cost.label);
	}
}

void Finish(bool preserveDeviceState = false)
{
	LogLabelCosts();
	BatchHooks::RemoveObserver(&g_observer);
	if (g_effectPassesReady)
	{
		EffectPasses::Watch(false);
		g_effectPassesReady = false;
	}
	g_commands.WaitIdle();
	if (IsLive(g_mode))
		StopLive();

	g_textures.Detach();
	g_geometry.Detach();
	g_effect.ForgetTargetViews();
	g_shadows.Clear();
	g_screen.ForgetPipelines();
	g_presentedCopy.Reset();
	g_loggedReasons.clear();
	if (!preserveDeviceState)
	{
		g_effect.ForgetPipelines();
		g_programs.Clear();
	}
	g_fixed.SetClock(Batch2D::NoClock());
	g_effect.SetClock(Batch2D::NoClock());
	g_on12.Reset();
	g_lastPicture.Reset();
	g_nativeMode = false;
	g_nativeDevice = nullptr;
	g_armed = false;
	sprintf_s(g_status, "finished");
	LOG("[FrameReplay] %s", FrameReplay::Report().c_str());
}

bool EnsureBlitShader()
{
	if (g_blitPixelShader)
		return true;

	const HlslCompiler::CompileFn compile = HlslCompiler::Compile();
	if (compile == nullptr)
		return false;

	static constexpr const char* kBlitHlsl = R"(
cbuffer Constants : register(b0)
{
	float4 uvRect;
};
Texture2D sourceTex : register(t0);
SamplerState linearClamp : register(s0);
struct PixelIn
{
	float4 pos : SV_Position;
	float2 uv : TEXCOORD0;
};
float4 main(PixelIn input) : SV_Target
{
	return sourceTex.Sample(linearClamp, uvRect.xy + input.uv * uvRect.zw);
}
)";
	ComRef<ID3DBlob> errors;
	return SUCCEEDED(compile(kBlitHlsl, strlen(kBlitHlsl), "StretchBlit", nullptr, nullptr, "main", "ps_5_0", 0, 0,
		g_blitPixelShader.Out(), errors.Out()));
}

bool RecordBlit(IDirect3DSurface9* source, const RECT* sourceRect, IDirect3DSurface9* destination,
	const RECT* destinationRect)
{
	if (destinationRect != nullptr)
	{
		D3DSURFACE_DESC to = {};
		destination->GetDesc(&to);
		if (!FrameReplay::CoversWhole(destinationRect, to.Width, to.Height))
			return false;
	}

	if (!EnsureBlitShader())
		return false;

	char reason[kReasonSize] = {};
	Shadow* from = g_shadows.Adopt(source, reason, kReasonSize);
	Shadow* to = from != nullptr ? g_shadows.Adopt(destination, reason, kReasonSize) : nullptr;
	if (to == nullptr || from->desc.MultiSampleType != D3DMULTISAMPLE_NONE)
		return false;

	g_shadows.NoteFirstUse(*from, false);
	g_shadows.NoteFirstUse(*to, true);
	EnsureRoom();
	g_shadows.Transition(*from, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	g_shadows.Transition(*to, D3D12_RESOURCE_STATE_RENDER_TARGET);

	const float sw = from->desc.Width > 0 ? static_cast<float>(from->desc.Width) : 1.0f;
	const float sh = from->desc.Height > 0 ? static_cast<float>(from->desc.Height) : 1.0f;
	Batch2D::ScreenPassDraw draw = {};
	draw.target = to->resource.Get();
	draw.pixelShader = { g_blitPixelShader->GetBufferPointer(), g_blitPixelShader->GetBufferSize() };
	draw.textures[0] = from->resource.Get();
	draw.linearFirst = true;
	draw.shaderKey = 0x424C495450533530ull;
	if (sourceRect != nullptr)
	{
		draw.constants[0] = static_cast<float>(sourceRect->left) / sw;
		draw.constants[1] = static_cast<float>(sourceRect->top) / sh;
		draw.constants[2] = static_cast<float>(sourceRect->right - sourceRect->left) / sw;
		draw.constants[3] = static_cast<float>(sourceRect->bottom - sourceRect->top) / sh;
	}
	else
	{
		draw.constants[0] = 0.0f;
		draw.constants[1] = 0.0f;
		draw.constants[2] = 1.0f;
		draw.constants[3] = 1.0f;
	}

	LabelNext("blit", to);
	if (!g_screen.Record(g_commands.List(), draw, reason, kReasonSize))
		return false;

	++g_tick.recorded;
	return true;
}

}

bool FrameReplay::Start(int ticks, Mode mode)
{
	if (g_armed || ticks <= 0 || BatchReplay::IsActive() || StageReplay::IsActive())
		return false;

	IDirect3DDevice9* device = SpriteBatcher::Device();
	if (device == nullptr || FAILED(device->QueryInterface(__uuidof(IDirect3DDevice9On12), g_on12.OutVoid())))
	{
		sprintf_s(g_status, "the game's device is not a D3D9On12 device");
		return false;
	}

	if (!BatchHooks::Install(g_status, sizeof(g_status)) || !EffectPasses::Install(g_status, sizeof(g_status)) || !EnsureRenderer())
		return false;

	g_mode = mode;
	if (IsLive(mode) && !StartLive())
		return false;

	g_shadows.Attach(g_on12.Get(), D3D9On12::Device(), &g_commands, &Setup());
	g_textures.Attach(D3D9On12::Device(), &Setup(), &g_shadows);
	g_geometry.Attach(D3D9On12::Device());
	if (!BatchHooks::AddObserver(&g_observer, true))
	{
		sprintf_s(g_status, "the batch hooks are full");
		return false;
	}

	EffectPasses::Watch(true);
	g_effectPassesReady = true;
	g_nativeMode = false;
	g_nativeDevice = nullptr;
	g_totals = {};
	g_costs = {};
	g_labels.Reset();
	g_ticksLeft = ticks;
	g_clock.StampEveryDraw(mode == Mode::Timed);
	g_fixed.SetClock(Clock());
	g_effect.SetClock(Clock());
	g_refusalsLogged = 0;
	g_othersLogged = 0;
	g_loggedReasons.clear();
	g_presentedCopy.Reset();
	g_matrixLines = 0;
	g_foreignLogged = false;
	g_modEffectsBlock = false;
	g_recording = false;
	g_stopAsked = false;
	g_armed = true;
	sprintf_s(g_status, "replaying");
	return true;
}

// The harness asks from its own thread; finishing there, between two ticks, cleared the shadows while the game thread was still
// drawing into them and crashed in the driver.
void FrameReplay::Stop()
{
	if (g_nativeMode)
	{
		Presenter::SetPredictor(nullptr, 0);
		return;
	}

	if (g_armed)
		g_stopAsked = true;
}

bool FrameReplay::StartPredicting(int testRate)
{
	if (g_nativeMode && g_armed)
	{
		SetPredictionEnabled(true, testRate);
		return true;
	}

	if (g_armed)
		return false;

	if (!g_predictor.Create(D3D9On12::Device()))
	{
		sprintf_s(g_status, "the predicted pictures' copy list could not be created");
		return false;
	}

	if (!Start(INT_MAX, Mode::Predict))
		return false;

	Presenter::SetPredictor(&g_predictor, testRate);
	return true;
}

bool FrameReplay::StartNative(IDirect3DDevice9* device)
{
	if (g_armed)
		return g_nativeMode;

	if (device == nullptr || !D3D9On12::IsNative())
		return false;

	if (!g_predictor.Create(D3D9On12::Device()))
	{
		sprintf_s(g_status, "the native D3D12 predictor could not be created");
		return false;
	}

	if (!BatchHooks::Install(g_status, sizeof(g_status)) || !EnsureRenderer())
		return false;

	g_mode = Mode::Predict;
	g_nativeMode = true;
	g_nativeDevice = device;
	g_on12.Reset();
	if (!StartLive())
	{
		g_nativeMode = false;
		g_nativeDevice = nullptr;
		return false;
	}

	g_shadows.Attach(nullptr, D3D9On12::Device(), &g_commands, &Setup());
	g_textures.Attach(D3D9On12::Device(), &Setup(), &g_shadows);
	g_geometry.Attach(D3D9On12::Device());
	if (!BatchHooks::AddObserver(&g_observer, true))
	{
		sprintf_s(g_status, "the batch hooks are full");
		g_nativeMode = false;
		g_nativeDevice = nullptr;
		return false;
	}

	g_effectPassesReady = false;
	EnsureEffectPassesInstalled();
	g_totals = {};
	g_costs = {};
	g_labels.Reset();
	g_ticksLeft = INT_MAX;
	g_clock.StampEveryDraw(false);
	g_fixed.SetClock(Batch2D::NoClock());
	g_effect.SetClock(Batch2D::NoClock());
	g_refusalsLogged = 0;
	g_othersLogged = 0;
	g_loggedReasons.clear();
	g_presentedCopy.Reset();
	g_matrixLines = 0;
	g_foreignLogged = false;
	g_modEffectsBlock = false;
	g_recording = false;
	g_stopAsked = false;
	g_armed = true;
	sprintf_s(g_status, "native %s", RendererChoice::Label(D3D9On12::Running()));
	OpenTick();
	LOG("[FrameReplay] %s rendering started (no D3D9On12)", g_status);
	return true;
}

void FrameReplay::SetPredictionEnabled(bool on, int testRate)
{
	if (!g_armed)
		return;

	g_wantProbe.store(on, std::memory_order_release);
	Presenter::SetPredictor(on ? &g_predictor : nullptr, on ? testRate : 0);
	if (!on)
		g_slots.ReleaseHeld();
}

bool FrameReplay::IsPredictionEnabled()
{
	return g_armed && g_wantProbe.load(std::memory_order_acquire);
}

ID3D12Resource* FrameReplay::CurrentPicture(uint32_t& serial)
{
	serial = g_pictureClean ? g_pictureSerial : 0;
	return g_lastPicture.Get();
}

void FrameReplay::OnDeviceLost()
{
	if (!g_armed)
		return;

	if (g_recording)
		CloseTick();

	// On a native D3D12 Reset the underlying ID3D12Device stays alive; keep compiled shaders and PSOs.
	Finish(g_nativeMode);
}

bool FrameReplay::IsActive()
{
	return g_armed;
}

bool FrameReplay::ModEffectsBlockPrediction()
{
	return g_modEffectsBlock;
}

namespace {

IDirect3DSurface9* RecordDetailDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& draw, float scaleX, float scaleY)
{
	char reason[kReasonSize] = {};
	if (EffectPasses::Current().effect == nullptr)
	{
		Fail("a stage detail draw", "it is outside an effect pass");
		return nullptr;
	}

	DrawTargets targets;
	ReadTargets(device, targets);
	Shadow* colour = nullptr;
	Shadow* extraColours[kMostTargets - 1] = {};
	UINT colourCount = 1;
	Shadow* depth = nullptr;
	if (!PrepareTargets(targets, false, colour, extraColours, colourCount, depth, reason))
	{
		Fail("a stage detail draw", reason);
		return nullptr;
	}

	NoteDrawnInto(colour, extraColours, colourCount, nullptr);
	const Batch2D::ScreenScale scale = { scaleX, scaleY };
	const Stage3D::PassRenderer renderer = { g_effect, g_programs, g_registers, &g_geometry };
	Stage3D::PassTarget target = {};
	target.colour = colour->resource.Get();
	target.depth = nullptr;
	target.scale = &scale;
	LabelPassDraw(colour);
	const UINT drawsBefore = g_effect.Draws();
	if (!Stage3D::RecordPassDraw(device, draw, renderer, g_textures, g_commands.List(), target, reason, kReasonSize))
	{
		Fail("a stage detail draw", reason);
		return nullptr;
	}

	++g_tick.recorded;
	NoteCandidate(EffectPasses::Current().effect, drawsBefore);
	return colour->surface.Get();
}

bool ResolveScreenTextures(const FrameReplay::ScreenPass& pass, Batch2D::ScreenPassDraw& draw, char* reason)
{
	for (int i = 0; i < FrameReplay::ScreenPass::kTextures; ++i)
	{
		if (!g_textures.Resolve(pass.textures[i], draw.textures[i], reason, kReasonSize))
			return false;
	}

	return true;
}

bool RecordScreenPass(const FrameReplay::ScreenPass& pass)
{
	char reason[kReasonSize] = {};
	Batch2D::ScreenPassDraw draw = {};
	if (!ResolveScreenTextures(pass, draw, reason))
	{
		Fail("a screen pass", reason);
		return false;
	}

	Shadow* target = g_shadows.Adopt(pass.target, reason, kReasonSize);
	if (target == nullptr)
	{
		Fail("a screen pass", reason);
		return false;
	}

	g_shadows.NoteFirstUse(*target, true);
	EnsureRoom();
	g_shadows.Transition(*target, D3D12_RESOURCE_STATE_RENDER_TARGET);
	draw.target = target->resource.Get();
	draw.pixelShader = pass.shader;
	draw.linearFirst = pass.linearFirst;
	draw.shaderKey = pass.shaderKey;
	memcpy(draw.constants, pass.constants, sizeof(draw.constants));
	LabelNext("screen pass", target);
	if (!g_screen.Record(g_commands.List(), draw, reason, kReasonSize))
	{
		Fail("a screen pass", reason);
		return false;
	}

	++g_tick.recorded;
	return true;
}

}

FrameReplay::RecordedScreenPass::RecordedScreenPass(const ScreenPass& pass)
{
	if (!g_recording)
		return;

	if (pass.shader.pShaderBytecode == nullptr || pass.shader.BytecodeLength == 0)
	{
		g_inScreenPass = true;
		if (IsLive(g_mode))
		{
			g_tainted = true;
			g_taintedByMod = true;
			g_pictureClean = false;
			return;
		}

		m_resyncTarget = pass.target;
		return;
	}

	m_target = RecordScreenPass(pass) ? pass.target : nullptr;
	g_inScreenPass = true;
}

FrameReplay::RecordedScreenPass::~RecordedScreenPass()
{
	g_inScreenPass = false;
	if (m_resyncTarget != nullptr)
	{
		Resync(m_resyncTarget);
		return;
	}

	if (m_target != nullptr)
		CheckAfter(m_target, "a screen pass");
}

FrameReplay::RecordedDetailDraw::RecordedDetailDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& draw, float scaleX,
	float scaleY)
{
	if (!g_recording)
		return;

	RecordFlushThatDrew();
	m_target = RecordDetailDraw(device, draw, scaleX, scaleY);
}

FrameReplay::RecordedDetailDraw::~RecordedDetailDraw()
{
	if (m_target != nullptr)
		CheckAfter(m_target, "a stage detail draw");
}

const char* FrameReplay::StatusText()
{
	return g_status;
}

std::string FrameReplay::Report()
{
	char text[384] = {};
	sprintf_s(text, "%s: %d ticks, %d targets, %d identical, %d differ (worst %u pixels, most %u), %d not compared | %d recorded, %d refused, %d copied from the game, %d failed, %d ticks to go",
		g_status, g_totals.ticks, g_totals.targets, g_totals.identical, g_totals.differing, g_totals.worstPixels, g_totals.worstDelta,
		g_totals.uncompared, g_totals.recorded, g_totals.refused, g_totals.resyncs, g_totals.failures, g_ticksLeft);
	if (IsLive(g_mode))
	{
		const int checks = g_live.checks > 0 ? g_live.checks : 1;
		constexpr double kMegabyte = 1024.0 * 1024.0;
		char live[768] = {};
		sprintf_s(live, " | live: %d published, %d broken, %d with foreign draws, %d without a slot, %d without a picture, %d sites (%d moving) from %d candidates, %d not found in the constants, %d Steam overlay draws let through | most a tick: %u effect draws in %.1f MB, %u fixed draws in %.1f MB | %d checks, mean pixels differing: replay %llu, holding %llu (%.3f a pixel), predicted %llu (%.3f a pixel)",
			g_live.published, g_live.broken, g_live.tainted, g_live.noSlot, g_live.noPicture, g_live.sites, g_live.moving, g_live.candidates, g_live.unmatched,
			g_live.steamDraws, g_live.mostEffectDraws, g_live.mostEffectBytes / kMegabyte, g_live.mostFixedDraws, g_live.mostFixedBytes / kMegabyte, g_live.checks,
			g_live.replayPixels / checks, g_live.holdPixels / checks, g_live.holdError / checks, g_live.predictedPixels / checks,
			g_live.predictedError / checks);
		char shadows[96] = {};
		sprintf_s(shadows, " | %d targets shadowed, %d dropped by the game, %d forgotten", g_live.shadows, g_live.droppedShadows,
			g_live.forgottenShadows);
		return std::string(text) + live + shadows + (g_modEffectsBlock ? " | the mod's own draws keep ticks from being predicted" : "");
	}

	if (!IsTimed(g_mode) || g_costs.Ticks() == 0)
		return text;

	const TickCost mean = g_costs.Mean();
	const TickCost& worst = g_costs.Worst();
	char costs[320] = {};
	sprintf_s(costs, " | timed %d ticks, %d draws: cpu mean %.3f ms (pipelines %.3f, uploads %.3f, commands %.3f), gpu in draws mean %.3f worst %.3f ms, first to last mean %.3f worst %.3f ms",
		g_costs.Ticks(), mean.draws, CpuMilliseconds(mean), mean.cpu[static_cast<int>(Batch2D::RecordPhase::Pipeline)],
		mean.cpu[static_cast<int>(Batch2D::RecordPhase::Upload)], mean.cpu[static_cast<int>(Batch2D::RecordPhase::Commands)], mean.gpuDraws,
		worst.gpuDraws, mean.gpuSpan, worst.gpuSpan);
	return std::string(text) + costs;
}

void FrameReplay::OnFrame()
{
	if (!g_armed)
		return;

	try
	{
		if (g_recording)
			CloseTick();

		if (g_ticksLeft <= 0 || g_stopAsked.exchange(false))
		{
			Finish();
			return;
		}

		OpenTick();
	}
	catch (const std::bad_alloc&)
	{
		Fail("frame tick", "out of memory");
	}
}

// Read after the flush, the effect's End had put the registers back and the BgGrade pass replayed black.
void FrameReplay::OnDraw(IDirect3DDevice9* device)
{
	g_flushDrew = g_flushDrew || g_inFlush;
	if (!g_inFlush || g_registers.Taken())
		return;

	g_registers.Take(device);
}

void FrameReplay::BeforeDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& draw, const void* caller)
{
	if (!g_recording || g_inFlush || ClosedBeforeForeignDraw(caller))
		return;

	try
	{
		ReadTargets(device, g_draw);
		g_resyncAfterDraw = true;
		if (EffectPasses::Current().effect == nullptr)
		{
			++g_tick.otherDraws;
			LogOther(caller);
			return;
		}

		++g_tick.passDraws;
		Shadow* colour = nullptr;
		Shadow* extraColours[kMostTargets - 1] = {};
		UINT colourCount = 1;
		Shadow* depth = nullptr;
		char reason[kReasonSize] = {};
		if (!PrepareTargets(g_draw, static_cast<bool>(g_draw.depth), colour, extraColours, colourCount, depth, reason))
		{
			Fail("a pass draw", reason);
			return;
		}

		NoteDrawnInto(colour, extraColours, colourCount, depth);
		const Stage3D::PassRenderer renderer = { g_effect, g_programs, g_registers, &g_geometry };
		Stage3D::PassTarget target = {};
		target.colour = colour->resource.Get();
		target.colourCount = colourCount;
		for (UINT i = 1; i < colourCount; ++i)
			target.extraColours[i - 1] = ResourceOf(extraColours[i - 1]);
		target.depth = ResourceOf(depth);
		LabelPassDraw(colour);
		if (g_tick.passDraws <= 2)
			LogMatrices("pass", EffectPasses::Current().effect, nullptr, 0, 0);
		const UINT drawsBefore = g_effect.Draws();
		if (!Stage3D::RecordPassDraw(device, draw, renderer, g_textures, g_commands.List(), target, reason, kReasonSize))
		{
			Refuse("a pass draw", reason);
			return;
		}

		++g_tick.recorded;
		NoteCandidate(EffectPasses::Current().effect, drawsBefore);
		g_resyncAfterDraw = false;
	}
	catch (const std::bad_alloc&)
	{
		Fail("a pass draw", "out of memory");
	}
}

void FrameReplay::AfterDraw()
{
	if (!g_recording || g_inFlush || !g_draw.colour)
		return;

	try
	{
		if (g_resyncAfterDraw)
			ResyncTargets(g_draw);
		else
			CheckAfter(g_draw.colour.Get(), "a pass draw");
	}
	catch (const std::bad_alloc&)
	{
		Fail("a pass draw", "out of memory");
	}

	g_resyncAfterDraw = false;
	ResetTargets(g_draw);
}

void FrameReplay::BeforeUnobservedDraw(const void* caller)
{
	if (g_inScreenPass)
	{
		g_unobservedPending = false;
		return;
	}

	g_unobservedPending = g_recording && !ClosedBeforeForeignDraw(caller);
}

void FrameReplay::AfterUnobservedDraw(IDirect3DDevice9* device, const void* caller)
{
	if (!g_unobservedPending)
		return;

	g_unobservedPending = false;
	++g_tick.otherDraws;
	LogOther(caller);
	DrawTargets targets;
	ReadTargets(device, targets);
	ResyncTargets(targets);
}

bool FrameReplay::TryRecordFixedPrimitiveUP(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, UINT primitiveCount,
	const void* vertexData, UINT stride)
{
	if (!g_nativeMode || !g_recording || g_inScreenPass || device == nullptr || vertexData == nullptr ||
		stride < 16u || primitiveCount == 0 || primitiveCount > 4096u || EffectPasses::Current().effect != nullptr)
	{
		return false;
	}

	UINT vertexCount = 0;
	if (type == D3DPT_TRIANGLELIST)
		vertexCount = primitiveCount * 3u;
	else if (type == D3DPT_TRIANGLESTRIP || type == D3DPT_TRIANGLEFAN)
		vertexCount = primitiveCount + 2u;
	else
		return false;

	if (vertexCount > 65535u)
		return false;

	DWORD fvf = 0;
	if (FAILED(device->GetFVF(&fvf)) || (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW ||
		(fvf & (D3DFVF_NORMAL | D3DFVF_PSIZE)) != 0)
	{
		return false;
	}

	UINT offset = 16u;
	const bool hasDiffuse = (fvf & D3DFVF_DIFFUSE) != 0;
	const UINT diffuseOffset = offset;
	if (hasDiffuse)
		offset += 4u;

	const bool hasSpecular = (fvf & D3DFVF_SPECULAR) != 0;
	const UINT specularOffset = offset;
	if (hasSpecular)
		offset += 4u;

	const UINT texCount = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
	const bool hasUv = texCount >= 1u;
	const UINT uvOffset = offset;
	if (hasUv)
		offset += 8u;

	if (offset > stride)
		return false;

	try
	{
		struct NativeFixedVertex
		{
			float x;
			float y;
			float z;
			float rhw;
			uint32_t diffuse;
			uint32_t specular;
			float u;
			float v;
		};

		static thread_local std::vector<NativeFixedVertex> vertices;
		static thread_local std::vector<uint16_t> indices;
		vertices.resize(vertexCount);

		const uint8_t* const raw = static_cast<const uint8_t*>(vertexData);
		for (UINT i = 0; i < vertexCount; ++i)
		{
			const uint8_t* const src = raw + static_cast<size_t>(i) * stride;
			NativeFixedVertex& dst = vertices[i];
			memcpy(&dst.x, src, 16u);
			if (hasDiffuse)
				memcpy(&dst.diffuse, src + diffuseOffset, 4u);
			else
				dst.diffuse = 0xFFFFFFFFu;
			if (hasSpecular)
				memcpy(&dst.specular, src + specularOffset, 4u);
			else
				dst.specular = 0u;
			if (hasUv)
				memcpy(&dst.u, src + uvOffset, 8u);
			else
			{
				dst.u = 0.0f;
				dst.v = 0.0f;
			}
		}

		indices.clear();
		indices.reserve(static_cast<size_t>(primitiveCount) * 3u);
		if (type == D3DPT_TRIANGLELIST)
		{
			for (UINT i = 0; i < vertexCount; ++i)
				indices.push_back(static_cast<uint16_t>(i));
		}
		else if (type == D3DPT_TRIANGLESTRIP)
		{
			for (UINT i = 0; i < primitiveCount; ++i)
			{
				const uint16_t a = static_cast<uint16_t>(i);
				const uint16_t b = static_cast<uint16_t>(i + 1u);
				const uint16_t c = static_cast<uint16_t>(i + 2u);
				if ((i & 1u) == 0u)
				{
					indices.push_back(a);
					indices.push_back(b);
					indices.push_back(c);
				}
				else
				{
					indices.push_back(b);
					indices.push_back(a);
					indices.push_back(c);
				}
			}
		}
		else
		{
			for (UINT i = 0; i < primitiveCount; ++i)
			{
				indices.push_back(0u);
				indices.push_back(static_cast<uint16_t>(i + 1u));
				indices.push_back(static_cast<uint16_t>(i + 2u));
			}
		}

		ComRef<IDirect3DSurface9> targetSurface;
		if (FAILED(device->GetRenderTarget(0, targetSurface.Out())) || !targetSurface)
			return false;

		char reason[kReasonSize] = {};
		Shadow* target = g_shadows.Adopt(targetSurface.Get(), reason, kReasonSize);
		if (target == nullptr)
			return false;

		ComRef<IDirect3DBaseTexture9> boundTex;
		device->GetTexture(0, boundTex.Out());
		g_textures.Hold(boundTex.Get());

		ID3D12Resource* texture12 = nullptr;
		if (boundTex && !g_textures.Resolve(boundTex.Get(), texture12, reason, kReasonSize))
			return false;

		auto readState = [device](D3DRENDERSTATETYPE state) {
			DWORD val = 0;
			device->GetRenderState(state, &val);
			return val;
		};

		Batch2D::GameBlend gameBlend = {};
		gameBlend.enabled = readState(D3DRS_ALPHABLENDENABLE);
		gameBlend.operation = readState(D3DRS_BLENDOP);
		gameBlend.source = readState(D3DRS_SRCBLEND);
		gameBlend.destination = readState(D3DRS_DESTBLEND);
		gameBlend.separateAlpha = readState(D3DRS_SEPARATEALPHABLENDENABLE);
		gameBlend.sourceAlpha = readState(D3DRS_SRCBLENDALPHA);
		gameBlend.destinationAlpha = readState(D3DRS_DESTBLENDALPHA);

		DWORD minFilter = D3DTEXF_LINEAR;
		DWORD magFilter = D3DTEXF_LINEAR;
		device->GetSamplerState(0, D3DSAMP_MINFILTER, &minFilter);
		device->GetSamplerState(0, D3DSAMP_MAGFILTER, &magFilter);

		D3DVIEWPORT9 viewport = {};
		device->GetViewport(&viewport);

		RECT scissor = { 0, 0, static_cast<LONG>(target->desc.Width), static_cast<LONG>(target->desc.Height) };
		if (readState(D3DRS_SCISSORTESTENABLE) != 0)
			device->GetScissorRect(&scissor);

		g_shadows.NoteFirstUse(*target, true);
		EnsureRoom();
		g_shadows.Transition(*target, D3D12_RESOURCE_STATE_RENDER_TARGET);

		Batch2D::FixedDraw draw = {};
		draw.target = target->resource.Get();
		draw.texture = texture12;
		draw.blend = Batch2D::ToTargetBlend(gameBlend);
		draw.blendIndex = 0xFFu;
		draw.linear = minFilter == D3DTEXF_LINEAR || minFilter == D3DTEXF_ANISOTROPIC;
		draw.magnifyLinear = magFilter == D3DTEXF_LINEAR || magFilter == D3DTEXF_ANISOTROPIC;
		draw.alphaTest = readState(D3DRS_ALPHATESTENABLE) != 0;
		draw.alphaReference = static_cast<float>(readState(D3DRS_ALPHAREF)) / 255.0f;
		draw.viewport = Batch2D::GameViewport(viewport);
		draw.screenScale = Batch2D::BoundScreenScale();
		draw.scissor = { scissor.left, scissor.top, scissor.right, scissor.bottom };
		draw.vertices = vertices.data();
		draw.vertexBytes = static_cast<uint32_t>(vertices.size() * sizeof(NativeFixedVertex));
		draw.stride = sizeof(NativeFixedVertex);
		draw.indices = indices.data();
		draw.indexCount = static_cast<uint32_t>(indices.size());

		LabelNext("fixed up", target);
		if (!g_fixed.Record(g_commands.List(), draw, reason, kReasonSize))
		{
			Fail("a fixed draw", reason);
			return false;
		}

		++g_tick.recorded;
		return true;
	}
	catch (const std::bad_alloc&)
	{
		Fail("a fixed draw", "out of memory");
		return false;
	}
}

void FrameReplay::OnClear(IDirect3DDevice9* device, DWORD count, const D3DRECT* rects, DWORD flags, D3DCOLOR colour, float z, DWORD stencil)
{
	if (!g_recording)
		return;

	try
	{
		++g_tick.clears;
		D3DVIEWPORT9 viewport = {};
		device->GetViewport(&viewport);
		DWORD scissorTest = FALSE;
		RECT scissor = {};
		device->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissorTest);
		const RECT* clip = scissorTest != FALSE && SUCCEEDED(device->GetScissorRect(&scissor)) ? &scissor : nullptr;

		D3D12_RECT areas[kMostClearRects] = {};
		const uint32_t areaCount = FrameReplay::ClearRects(count, rects, viewport, clip, areas, kMostClearRects);
		if (areaCount == 0)
			return;

		DrawTargets targets;
		ReadTargets(device, targets);

		if ((flags & D3DCLEAR_TARGET) != 0)
		{
			if (targets.colour)
			{
				ClearColourTarget(targets.colour.Get(), colour, areas, areaCount);
				CheckAfter(targets.colour.Get(), "a clear");
			}

			for (UINT i = 1; i < targets.colourCount; ++i)
			{
				if (targets.extraColours[i - 1])
				{
					ClearColourTarget(targets.extraColours[i - 1].Get(), colour, areas, areaCount);
					CheckAfter(targets.extraColours[i - 1].Get(), "a clear");
				}
			}
		}

		if ((flags & kDepthClears) != 0 && targets.depth)
			ClearDepthTarget(targets.depth.Get(), flags, z, stencil, areas, areaCount);
	}
	catch (const std::bad_alloc&)
	{
		Fail("a clear", "out of memory");
	}
}

void FrameReplay::OnColorFill(IDirect3DSurface9* surface, const RECT* rect, D3DCOLOR colour)
{
	if (!g_recording || surface == nullptr)
		return;

	try
	{
		D3DSURFACE_DESC desc = {};
		if (FAILED(surface->GetDesc(&desc)) || desc.Width == 0 || desc.Height == 0)
			return;

		D3D12_RECT area = { 0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height) };
		if (rect != nullptr)
		{
			area.left = rect->left > 0 ? rect->left : 0;
			area.top = rect->top > 0 ? rect->top : 0;
			area.right = rect->right < static_cast<LONG>(desc.Width) ? rect->right : static_cast<LONG>(desc.Width);
			area.bottom = rect->bottom < static_cast<LONG>(desc.Height) ? rect->bottom : static_cast<LONG>(desc.Height);
			if (area.right <= area.left || area.bottom <= area.top)
				return;
		}

		++g_tick.clears;
		ClearColourTarget(surface, colour, &area, 1);
		CheckAfter(surface, "a ColorFill");
	}
	catch (const std::bad_alloc&)
	{
		Fail("a ColorFill", "out of memory");
	}
}

void FrameReplay::OnStretchRect(IDirect3DSurface9* source, const RECT* sourceRect, IDirect3DSurface9* destination, const RECT* destinationRect)
{
	if (!g_recording || source == nullptr || destination == nullptr)
		return;

	try
	{
		++g_tick.copies;
		RecordFlushThatDrew();
		D3DSURFACE_DESC from = {};
		D3DSURFACE_DESC to = {};
		source->GetDesc(&from);
		destination->GetDesc(&to);
		const bool whole = FrameReplay::CoversWhole(sourceRect, from.Width, from.Height) &&
			FrameReplay::CoversWhole(destinationRect, to.Width, to.Height);
		const FrameReplay::CopyKind kind = FrameReplay::CopyKindOf(ShapeOf(from), ShapeOf(to), whole);
		if (kind != FrameReplay::CopyKind::Refused)
		{
			RecordCopy(source, destination, kind);
			CheckAfter(destination, kind == FrameReplay::CopyKind::Copy ? "a copy" : "a resolve");
			return;
		}

		if (RecordBlit(source, sourceRect, destination, destinationRect))
		{
			CheckAfter(destination, "a blit");
			return;
		}

		Refuse("a StretchRect", "it scales, crops or converts");
		Resync(destination);
	}
	catch (const std::bad_alloc&)
	{
		Fail("a StretchRect", "out of memory");
	}
}
