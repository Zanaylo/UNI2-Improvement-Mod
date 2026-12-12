#include "D3D9/Stage3D/StageProbe.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Batch2D/EffectCalls.h"
#include "D3D9/Batch2D/TechniqueTable.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Device/DeviceMethods.h"
#include "D3D9/Draw/DrawKinds.h"
#include "D3D9/Stage3D/EffectPasses.h"

#include <cstdint>
#include <cstdio>
#include <memory>

namespace {

struct DrawKey
{
	uint32_t caller;
	uint32_t fvf;
	uint32_t declared;
	uint32_t stride;
	uint32_t vertexPool;
	uint32_t vertexUsage;
	uint32_t indexFormat;
	uint32_t indexPool;
	uint32_t targetWidth;
	uint32_t targetHeight;
	uint32_t targetFormat;
	uint32_t multisample;
	uint32_t depth;
	uint32_t depthWrite;
	uint32_t depthFunction;
	uint32_t blend;
	uint32_t sourceBlend;
	uint32_t destinationBlend;
	uint32_t alphaTest;
	uint32_t alphaReference;
	uint32_t cull;
	uint32_t lighting;
	uint32_t fog;
	uint32_t textureFormat;
	uint32_t texturePool;
	uint32_t filter;
	uint32_t address;
	uint32_t shaders;
	uint32_t technique;
};

using Kinds = DrawKinds::Kinds<DrawKey>;

constexpr uint32_t kUnread = 0xffffffff;
constexpr uint32_t kVertexShaderBound = 1;
constexpr uint32_t kPixelShaderBound = 2;
constexpr int kReportedKinds = 64;

Kinds g_kinds;
Batch2D::TechniqueTable g_techniques("none", &EffectCalls::TechniqueName);
uint32_t g_draws = 0;
uint32_t g_primitives = 0;
bool g_recording = false;
char g_status[96] = "not started";

uint32_t RenderState(IDirect3DDevice9* device, D3DRENDERSTATETYPE type)
{
	DWORD value = kUnread;
	device->GetRenderState(type, &value);
	return value;
}

uint32_t SamplerState(IDirect3DDevice9* device, D3DSAMPLERSTATETYPE type)
{
	DWORD value = kUnread;
	device->GetSamplerState(0, type, &value);
	return value;
}

void ReadStream(IDirect3DDevice9* device, DrawKey& key)
{
	IDirect3DVertexBuffer9* vertices = nullptr;
	UINT offset = 0;
	if (SUCCEEDED(device->GetStreamSource(0, &vertices, &offset, &key.stride)) && vertices != nullptr)
	{
		D3DVERTEXBUFFER_DESC desc = {};
		vertices->GetDesc(&desc);
		key.vertexPool = desc.Pool;
		key.vertexUsage = desc.Usage;
		vertices->Release();
	}

	IDirect3DIndexBuffer9* indices = nullptr;
	if (SUCCEEDED(device->GetIndices(&indices)) && indices != nullptr)
	{
		D3DINDEXBUFFER_DESC desc = {};
		indices->GetDesc(&desc);
		key.indexFormat = desc.Format;
		key.indexPool = desc.Pool;
		indices->Release();
	}

	DWORD fvf = 0;
	device->GetFVF(&fvf);
	key.fvf = fvf;

	IDirect3DVertexDeclaration9* declaration = nullptr;
	if (fvf == 0 && SUCCEEDED(device->GetVertexDeclaration(&declaration)) && declaration != nullptr)
	{
		key.declared = 1;
		declaration->Release();
	}
}

void ReadTarget(IDirect3DDevice9* device, DrawKey& key)
{
	IDirect3DSurface9* target = nullptr;
	if (FAILED(device->GetRenderTarget(0, &target)) || target == nullptr)
		return;

	D3DSURFACE_DESC desc = {};
	target->GetDesc(&desc);
	key.targetWidth = desc.Width;
	key.targetHeight = desc.Height;
	key.targetFormat = desc.Format;
	key.multisample = desc.MultiSampleType;
	target->Release();
}

void ReadTexture(IDirect3DDevice9* device, DrawKey& key)
{
	IDirect3DBaseTexture9* texture = nullptr;
	if (FAILED(device->GetTexture(0, &texture)) || texture == nullptr)
		return;

	key.textureFormat = kUnread;
	if (texture->GetType() == D3DRTYPE_TEXTURE)
	{
		D3DSURFACE_DESC desc = {};
		static_cast<IDirect3DTexture9*>(texture)->GetLevelDesc(0, &desc);
		key.textureFormat = desc.Format;
		key.texturePool = desc.Pool;
	}

	texture->Release();
}

uint32_t BoundShaders(IDirect3DDevice9* device)
{
	IDirect3DVertexShader9* vertex = nullptr;
	IDirect3DPixelShader9* pixel = nullptr;
	device->GetVertexShader(&vertex);
	device->GetPixelShader(&pixel);

	const uint32_t bound = (vertex != nullptr ? kVertexShaderBound : 0) | (pixel != nullptr ? kPixelShaderBound : 0);
	if (vertex != nullptr)
		vertex->Release();
	if (pixel != nullptr)
		pixel->Release();

	return bound;
}

DrawKey KeyOf(IDirect3DDevice9* device, const void* caller)
{
	DrawKey key = {};
	key.caller = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(caller) - GetGameBaseAddress());
	ReadStream(device, key);
	ReadTarget(device, key);
	ReadTexture(device, key);
	key.depth = RenderState(device, D3DRS_ZENABLE);
	key.depthWrite = RenderState(device, D3DRS_ZWRITEENABLE);
	key.depthFunction = RenderState(device, D3DRS_ZFUNC);
	key.blend = RenderState(device, D3DRS_ALPHABLENDENABLE);
	key.sourceBlend = RenderState(device, D3DRS_SRCBLEND);
	key.destinationBlend = RenderState(device, D3DRS_DESTBLEND);
	key.alphaTest = RenderState(device, D3DRS_ALPHATESTENABLE);
	key.alphaReference = RenderState(device, D3DRS_ALPHAREF);
	key.cull = RenderState(device, D3DRS_CULLMODE);
	key.lighting = RenderState(device, D3DRS_LIGHTING);
	key.fog = RenderState(device, D3DRS_FOGENABLE);
	key.filter = SamplerState(device, D3DSAMP_MAGFILTER);
	key.address = SamplerState(device, D3DSAMP_ADDRESSU);
	key.shaders = BoundShaders(device);

	const EffectPasses::Pass pass = EffectPasses::Current();
	key.technique = g_techniques.IndexOf(pass.effect, pass.technique);
	return key;
}

double PerTick(uint32_t value, uint32_t ticks)
{
	return ticks == 0 ? 0.0 : static_cast<double>(value) / ticks;
}

void LogKind(const DrawKinds::Tally<DrawKey>& kind, uint32_t ticks)
{
	const DrawKey& key = kind.key;
	LOG("[Stage3D] %6.2f draws/tick %8.1f primitives/tick in %5.1f%% of ticks | caller 0x%x technique %s shaders %u | fvf 0x%x decl %u stride %u vb pool %u usage 0x%x ib format %u pool %u",
		PerTick(kind.count, ticks), PerTick(kind.primitives, ticks), ticks == 0 ? 0.0 : 100.0 * kind.ticks / ticks, key.caller,
		g_techniques.NameOf(static_cast<uint16_t>(key.technique)), key.shaders, key.fvf, key.declared, key.stride, key.vertexPool,
		key.vertexUsage, key.indexFormat, key.indexPool);
	LOG("[Stage3D]     target %ux%u format %u ms %u | z %u write %u func %u | blend %u %u/%u | atest %u ref %u | cull %u light %u fog %u | tex format %u pool %u filter %u address %u",
		key.targetWidth, key.targetHeight, key.targetFormat, key.multisample, key.depth, key.depthWrite, key.depthFunction, key.blend,
		key.sourceBlend, key.destinationBlend, key.alphaTest, key.alphaReference, key.cull, key.lighting, key.fog, key.textureFormat,
		key.texturePool, key.filter, key.address);
}

void LogDrawEntry()
{
	IDirect3DDevice9* device = DeviceHooks::GetDevice();
	if (device == nullptr)
		return;

	void* const entry = (*reinterpret_cast<void***>(device))[DeviceMethods::kDrawIndexedPrimitive];
	HMODULE module = nullptr;
	char name[MAX_PATH] = "?";
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		static_cast<const char*>(entry), &module))
		GetModuleFileNameA(module, name, MAX_PATH);

	LOG("[Stage3D] the device's DrawIndexedPrimitive is 0x%p in %s", entry, name);
}

}

bool StageProbe::Start()
{
	if (!EffectPasses::Install(g_status, sizeof(g_status)))
		return false;

	LogDrawEntry();
	g_kinds.Reset();
	g_draws = 0;
	g_primitives = 0;
	EffectPasses::Watch(true);
	g_recording = true;
	sprintf_s(g_status, "recording");
	return true;
}

void StageProbe::Stop()
{
	if (!g_recording)
		return;

	g_recording = false;
	EffectPasses::Watch(false);
	sprintf_s(g_status, "stopped");
}

bool StageProbe::IsActive()
{
	return g_recording;
}

std::string StageProbe::Report()
{
	const auto kinds = std::make_unique<Kinds>(g_kinds);
	const uint32_t ticks = kinds->Ticks();
	char summary[192] = {};
	sprintf_s(summary, "%s: %u ticks, %.1f draws/tick, %.1f primitives/tick, %d kinds (%u dropped)", g_status, ticks,
		PerTick(g_draws, ticks), PerTick(g_primitives, ticks), kinds->Count(), kinds->Dropped());

	LOG("[Stage3D] %s", summary);
	kinds->SortByCount();
	for (int index = 0; index < kinds->Count() && index < kReportedKinds; ++index)
		LogKind(kinds->At(index), ticks);

	return std::string(summary) + ", report in the log";
}

void StageProbe::OnFrame()
{
	if (g_recording)
		g_kinds.CloseTick();
}

void StageProbe::OnDraw(IDirect3DDevice9* device, UINT primitives, const void* caller)
{
	if (!g_recording)
		return;

	g_kinds.Add(KeyOf(device, caller), primitives);
	++g_draws;
	g_primitives += primitives;
}
