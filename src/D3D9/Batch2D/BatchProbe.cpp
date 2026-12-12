#include "D3D9/Batch2D/BatchProbe.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Batch2D/BatchHooks.h"
#include "D3D9/Batch2D/BatchKinds.h"
#include "D3D9/Batch2D/EffectCalls.h"
#include "D3D9/Batch2D/SpriteBatcher.h"
#include "D3D9/Batch2D/TechniqueTable.h"

#include <d3d9.h>

#include <cstdio>
#include <cstring>
#include <memory>

namespace {

using Batch2D::BatchKey;
using Batch2D::BatchKinds;
using Batch2D::KindTally;

struct Target
{
	IDirect3DSurface9* surface;
	D3DSURFACE_DESC desc;
};

struct Window
{
	uint32_t ticks;
	uint32_t batches;
	uint32_t primitives;
	uint32_t effectBatches;
	uint32_t emptyFlushes;
	uint32_t targetSwitches;
	uint32_t mostBatches;
};

using BatchHooks::Batch;
using SpriteBatcher::BatchState;

constexpr int kMostTargets = 16;
constexpr int kReportedKinds = 48;
constexpr uint32_t kTicksPerWindow = 60;
constexpr uint16_t kFixedFunction = Batch2D::TechniqueTable::kNone;
constexpr uint32_t kUnknownTarget = 0xff;
constexpr uint32_t kNotATexture = 0xffffffff;

BatchKinds g_kinds;
Batch2D::TechniqueTable g_techniques("fixed", &EffectCalls::TechniqueName);
Target g_targets[kMostTargets] = {};
int g_targetCount = 0;
Window g_window = {};
Window g_total = {};
uint32_t g_batchesThisTick = 0;
uint32_t g_lastTarget = kUnknownTarget;
bool g_dumpNext = false;
bool g_dumping = false;
bool g_recording = false;
char g_status[96] = "not started";

uint16_t TechniqueOf(uint16_t binding)
{
	const void* effect = nullptr;
	const void* handle = nullptr;

	return SpriteBatcher::ReadEffect(binding, effect, handle) ? g_techniques.IndexOf(effect, handle) : kFixedFunction;
}

IDirect3DSurface9* CurrentTarget()
{
	IDirect3DDevice9* device = SpriteBatcher::Device();
	IDirect3DSurface9* surface = nullptr;

	if (device == nullptr || FAILED(device->GetRenderTarget(0, &surface)))
		return nullptr;

	surface->Release();
	return surface;
}

uint32_t TargetOf(IDirect3DSurface9* surface)
{
	for (int index = 0; index < g_targetCount; ++index)
	{
		if (g_targets[index].surface == surface)
			return static_cast<uint32_t>(index);
	}

	if (surface == nullptr || g_targetCount >= kMostTargets)
		return kUnknownTarget;

	Target& target = g_targets[g_targetCount];
	target = { surface, {} };
	surface->GetDesc(&target.desc);
	return static_cast<uint32_t>(g_targetCount++);
}

uint32_t TextureFormatOf(IDirect3DBaseTexture9* texture)
{
	if (texture == nullptr)
		return D3DFMT_UNKNOWN;

	if (texture->GetType() != D3DRTYPE_TEXTURE)
		return kNotATexture;

	D3DSURFACE_DESC desc = {};
	return SUCCEEDED(static_cast<IDirect3DTexture9*>(texture)->GetLevelDesc(0, &desc)) ? desc.Format : kNotATexture;
}

const char* BoundShaders(IDirect3DDevice9* device)
{
	IDirect3DVertexShader9* vertex = nullptr;
	IDirect3DPixelShader9* pixel = nullptr;
	device->GetVertexShader(&vertex);
	device->GetPixelShader(&pixel);

	const char* bound = vertex == nullptr && pixel == nullptr ? "none" : vertex == nullptr ? "pixel" : pixel == nullptr ? "vertex" : "both";
	if (vertex != nullptr)
		vertex->Release();
	if (pixel != nullptr)
		pixel->Release();

	return bound;
}

DWORD StageState(IDirect3DDevice9* device, DWORD stage, D3DTEXTURESTAGESTATETYPE type)
{
	DWORD value = kNotATexture;
	device->GetTextureStageState(stage, type, &value);
	return value;
}

DWORD RenderState(IDirect3DDevice9* device, D3DRENDERSTATETYPE type)
{
	DWORD value = kNotATexture;
	device->GetRenderState(type, &value);
	return value;
}

void DumpFixedState()
{
	IDirect3DDevice9* device = SpriteBatcher::Device();
	DWORD addressU = kNotATexture;

	if (device == nullptr)
		return;

	device->GetSamplerState(0, D3DSAMP_ADDRESSU, &addressU);
	LOG("[Batch2D]   stage0 color %u(%u,%u) alpha %u(%u,%u) stage1 color %u alpha %u | alphatest %u ref %u func %u specular %u fog %u address %u shaders %s",
		StageState(device, 0, D3DTSS_COLOROP), StageState(device, 0, D3DTSS_COLORARG1), StageState(device, 0, D3DTSS_COLORARG2),
		StageState(device, 0, D3DTSS_ALPHAOP), StageState(device, 0, D3DTSS_ALPHAARG1), StageState(device, 0, D3DTSS_ALPHAARG2),
		StageState(device, 1, D3DTSS_COLOROP), StageState(device, 1, D3DTSS_ALPHAOP), RenderState(device, D3DRS_ALPHATESTENABLE),
		RenderState(device, D3DRS_ALPHAREF), RenderState(device, D3DRS_ALPHAFUNC), RenderState(device, D3DRS_SPECULARENABLE),
		RenderState(device, D3DRS_FOGENABLE), addressU, BoundShaders(device));
}

void DumpBatch(const BatchKey& key, const BatchState& state, uint32_t primitives)
{
	LOG("[Batch2D] batch target %u fvf 0x%x primitive %u stride %u texture %p format %u blend %u filter %u technique %s primitives %u",
		key.target, key.fvf, key.primitive, state.stride, state.texture, key.textureFormat, key.blend, key.filter,
		g_techniques.NameOf(key.technique), primitives);

	if (key.technique == kFixedFunction)
		DumpFixedState();
}

void Record(const BatchState& state, uint32_t primitives)
{
	if (primitives == 0)
	{
		++g_window.emptyFlushes;
		return;
	}

	BatchKey key = {};
	key.target = TargetOf(state.target != nullptr ? state.target : CurrentTarget());
	key.fvf = state.fvf;
	key.primitive = state.primitive;
	key.textureFormat = TextureFormatOf(state.texture);
	key.technique = TechniqueOf(state.binding);
	key.blend = state.blend;
	key.filter = state.filter;
	g_kinds.Add(key, primitives);

	++g_batchesThisTick;
	g_window.primitives += primitives;
	g_window.effectBatches += key.technique == kFixedFunction ? 0 : 1;
	g_window.targetSwitches += g_lastTarget != kUnknownTarget && g_lastTarget != key.target ? 1 : 0;
	g_lastTarget = key.target;

	if (g_dumping)
		DumpBatch(key, state, primitives);
}

class Recorder : public BatchHooks::IObserver
{
public:
	void BeforeFlush(const Batch& batch) override
	{
		Record(batch.state, batch.primitives);
	}

	void AfterFlush(const Batch&) override
	{
	}
};

Recorder g_recorder;

void Add(Window& into, const Window& more)
{
	into.ticks += more.ticks;
	into.batches += more.batches;
	into.primitives += more.primitives;
	into.effectBatches += more.effectBatches;
	into.emptyFlushes += more.emptyFlushes;
	into.targetSwitches += more.targetSwitches;
	into.mostBatches = more.mostBatches > into.mostBatches ? more.mostBatches : into.mostBatches;
}

double PerTick(uint32_t value, uint32_t ticks)
{
	return ticks == 0 ? 0.0 : static_cast<double>(value) / ticks;
}

std::string Describe(const Window& window)
{
	char text[256] = {};
	sprintf_s(text, "%u ticks, %.1f batches/tick (most %u), %.1f primitives/tick, %.1f with an effect, %.1f target switches, %.1f empty flushes",
		window.ticks, PerTick(window.batches, window.ticks), window.mostBatches, PerTick(window.primitives, window.ticks),
		PerTick(window.effectBatches, window.ticks), PerTick(window.targetSwitches, window.ticks),
		PerTick(window.emptyFlushes, window.ticks));
	return text;
}

void LogTargets()
{
	for (int index = 0; index < g_targetCount; ++index)
	{
		const D3DSURFACE_DESC& desc = g_targets[index].desc;
		LOG("[Batch2D] target %d: %ux%u format %u multisample %u", index, desc.Width, desc.Height, desc.Format,
			desc.MultiSampleType);
	}
}

void LogKinds(BatchKinds& kinds)
{
	const uint32_t ticks = kinds.Ticks();
	kinds.SortByCount();

	for (int index = 0; index < kinds.Count() && index < kReportedKinds; ++index)
	{
		const KindTally& kind = kinds.At(index);
		LOG("[Batch2D] %6.2f batches/tick %7.1f primitives/tick in %5.1f%% of ticks | target %u fvf 0x%x primitive %u format %u blend %u filter %u technique %s",
			PerTick(kind.count, ticks), PerTick(kind.primitives, ticks), ticks == 0 ? 0.0 : 100.0 * kind.ticks / ticks,
			kind.key.target, kind.key.fvf, kind.key.primitive, kind.key.textureFormat, kind.key.blend, kind.key.filter,
			g_techniques.NameOf(kind.key.technique));
	}
}
}

bool BatchProbe::Start()
{
	if (!BatchHooks::Install(g_status, sizeof(g_status)))
		return false;

	g_kinds.Reset();
	g_window = {};
	g_total = {};
	g_batchesThisTick = 0;
	g_lastTarget = kUnknownTarget;
	g_recording = BatchHooks::AddObserver(&g_recorder, false);
	if (!g_recording)
		return false;

	sprintf_s(g_status, "recording");
	return true;
}

void BatchProbe::Stop()
{
	if (!g_recording)
		return;

	g_recording = false;
	g_dumping = false;
	g_dumpNext = false;
	BatchHooks::RemoveObserver(&g_recorder);
	sprintf_s(g_status, "stopped");
}

bool BatchProbe::Dump()
{
	if (!g_recording)
		return false;

	g_dumpNext = true;
	return true;
}

std::string BatchProbe::Report()
{
	Window total = g_total;
	Add(total, g_window);

	const std::string summary = std::string(g_status) + ": " + Describe(total);
	const auto kinds = std::make_unique<BatchKinds>(g_kinds);

	LOG("[Batch2D] %s", summary.c_str());
	LogTargets();
	LogKinds(*kinds);
	return summary + ", report in the log";
}

void BatchProbe::OnFrame()
{
	if (!g_recording)
		return;

	g_kinds.CloseTick();
	g_window.batches += g_batchesThisTick;
	g_window.mostBatches = g_batchesThisTick > g_window.mostBatches ? g_batchesThisTick : g_window.mostBatches;
	++g_window.ticks;
	g_batchesThisTick = 0;
	g_lastTarget = kUnknownTarget;

	if (g_dumping)
		LOG("[Batch2D] end of the dumped tick");

	g_dumping = g_dumpNext;
	g_dumpNext = false;

	if (g_window.ticks < kTicksPerWindow)
		return;

	Add(g_total, g_window);
	g_window = {};
}
