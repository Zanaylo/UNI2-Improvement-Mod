#include "D3D9/Batch2D/BatchDraw.h"

#include "D3D9/Batch2D/EffectCalls.h"
#include "D3D9/Batch2D/EffectSampler.h"
#include "D3D9/Batch2D/FixedStateTranslation.h"
#include "D3D9/Batch2D/FvfLayout.h"
#include "D3D9/Device/ScaledTargets.h"
#include "D3D9/Device/SmoothMagnification.h"
#include "D3D9/Stage3D/DepthState.h"
#include "D3D9/Stage3D/EffectPasses.h"

#include <cstdio>
#include <cstring>

namespace Batch2D {

namespace {

constexpr float kAlphaScale = 255.0f;

DWORD State(IDirect3DDevice9* device, D3DRENDERSTATETYPE type)
{
	DWORD value = 0;
	device->GetRenderState(type, &value);
	return value;
}

D3D12_RECT ClipOf(IDirect3DDevice9* device, const D3DVIEWPORT9& viewport)
{
	D3D12_RECT clip = { static_cast<LONG>(viewport.X), static_cast<LONG>(viewport.Y),
		static_cast<LONG>(viewport.X + viewport.Width), static_cast<LONG>(viewport.Y + viewport.Height) };

	RECT scissor = {};
	if (State(device, D3DRS_SCISSORTESTENABLE) == FALSE || FAILED(device->GetScissorRect(&scissor)))
		return clip;

	clip.left = scissor.left > clip.left ? scissor.left : clip.left;
	clip.top = scissor.top > clip.top ? scissor.top : clip.top;
	clip.right = scissor.right < clip.right ? scissor.right : clip.right;
	clip.bottom = scissor.bottom < clip.bottom ? scissor.bottom : clip.bottom;
	return clip;
}

void ReadTechnique(uint16_t binding, CapturedBatch& captured)
{
	captured.effect = nullptr;
	captured.technique = nullptr;
	strcpy_s(captured.techniqueName, "fixed");
	if (!SpriteBatcher::ReadEffect(binding, captured.effect, captured.technique))
		return;

	if (!EffectCalls::TechniqueName(captured.effect, captured.technique, captured.techniqueName, sizeof(captured.techniqueName)))
		strcpy_s(captured.techniqueName, "unnamed");
}

void ReadDeviceState(IDirect3DDevice9* device, CapturedBatch& captured)
{
	device->GetViewport(&captured.viewport);
	captured.screenScale = BoundScreenScale();
	captured.alphaTest = State(device, D3DRS_ALPHATESTENABLE) != FALSE;
	captured.alphaReference = State(device, D3DRS_ALPHAREF);
	captured.cull = State(device, D3DRS_CULLMODE);
	captured.scissor = ClipOf(device, captured.viewport);
	captured.depthState = Stage3D::ToDepthState(State(device, D3DRS_ZENABLE), State(device, D3DRS_ZWRITEENABLE),
		State(device, D3DRS_ZFUNC));
}

bool FiltersLinearly(const CapturedBatch& captured)
{
	return ToFilter(SpriteBatcher::ReadMagnification(captured.state.filter)) != D3D12_FILTER_MIN_MAG_MIP_POINT;
}

bool MagnifiesLinearly(const CapturedBatch& captured)
{
	if (captured.texture == nullptr || !ScaledTargets::BoundIsScaled())
		return false;

	return SmoothMagnification::Smooths(captured.texture, SpriteBatcher::ReadMagnification(captured.state.filter));
}

D3D12_RENDER_TARGET_BLEND_DESC BlendOf(const CapturedBatch& captured)
{
	GameBlend blend = {};
	SpriteBatcher::ReadBlend(captured.state.blend, blend);
	return ToTargetBlend(blend);
}

float AlphaReference(const CapturedBatch& captured)
{
	return static_cast<float>(captured.alphaReference) / kAlphaScale;
}

bool TestsDepth(const BatchTarget& target, const CapturedBatch& captured)
{
	return target.depth != nullptr && captured.depthState.DepthEnable != FALSE;
}

FixedDraw FixedDrawOf(const CapturedBatch& captured, ID3D12Resource* target, ID3D12Resource* texture)
{
	FixedDraw draw = {};
	draw.target = target;
	draw.texture = texture;
	draw.blend = BlendOf(captured);
	draw.blendIndex = captured.state.blend;
	draw.linear = FiltersLinearly(captured);
	draw.magnifyLinear = captured.magnifyLinear;
	draw.alphaTest = captured.alphaTest;
	draw.alphaReference = AlphaReference(captured);
	draw.viewport = GameViewport(captured.viewport);
	draw.screenScale = captured.screenScale;
	draw.scissor = captured.scissor;
	draw.vertices = captured.vertices.data();
	draw.vertexBytes = static_cast<uint32_t>(captured.vertices.size());
	draw.stride = captured.stride;
	draw.indices = captured.indices.data();
	draw.indexCount = static_cast<uint32_t>(captured.indices.size());
	return draw;
}

bool RecordFixed(const BatchRenderers& renderers, ID3D12GraphicsCommandList* list, const BatchTarget& target, ITextureSource& textures,
	const CapturedBatch& captured, char* reason, size_t capacity)
{
	if (TestsDepth(target, captured))
	{
		sprintf_s(reason, capacity, "a fixed-function batch tests depth");
		return false;
	}

	ID3D12Resource* texture = nullptr;
	return textures.Resolve(captured.texture, texture, reason, capacity) &&
		renderers.fixed.Record(list, FixedDrawOf(captured, target.colour, texture), reason, capacity);
}

bool RecordEffect(const BatchRenderers& renderers, ID3D12GraphicsCommandList* list, const BatchTarget& target, ITextureSource& textures,
	const RegisterSnapshot& registers, const CapturedBatch& captured, char* reason, size_t capacity)
{
	EffectDraw draw = {};
	if (!VertexLayoutOf(captured.state.fvf, draw.layout))
	{
		sprintf_s(reason, capacity, "FVF 0x%x has no vertex layout", captured.state.fvf);
		return false;
	}

	draw.program = renderers.programs.For(captured.effect, captured.techniqueName, draw.layout.pretransformed,
		reason, capacity, captured.passIndex);
	std::vector<uint8_t> vertexConstants;
	std::vector<uint8_t> pixelConstants;
	if (draw.program == nullptr ||
		!PackStages(*draw.program, captured.effect, registers, vertexConstants, pixelConstants, reason, capacity) ||
		!BindSamplers(*draw.program, captured.effect, captured.texture, FiltersLinearly(captured), textures, draw, reason, capacity))
		return false;

	draw.target = target.colour;
	draw.targetCount = target.colourCount > 0 && target.colourCount <= EffectDraw::kMostTargets ? target.colourCount : 1u;
	for (UINT i = 1; i < draw.targetCount; ++i)
		draw.extraTargets[i - 1] = target.extraColours[i - 1];
	if (TestsDepth(target, captured))
	{
		draw.depth = target.depth;
		draw.depthFormat = target.depthFormat;
		draw.depthState = captured.depthState;
	}

	draw.vertexConstants = vertexConstants.data();
	draw.pixelConstants = pixelConstants.data();
	draw.blend = BlendOf(captured);
	draw.cull = ToCullMode(captured.cull);
	draw.alphaTest = captured.alphaTest;
	draw.alphaReference = AlphaReference(captured);
	draw.viewport = GameViewport(captured.viewport);
	draw.screenScale = captured.screenScale;
	draw.scissor = captured.scissor;
	draw.vertices = captured.vertices.data();
	draw.vertexBytes = static_cast<uint32_t>(captured.vertices.size());
	draw.indices = captured.indices.data();
	draw.indexFormat = DXGI_FORMAT_R16_UINT;
	draw.indexCount = static_cast<uint32_t>(captured.indices.size());
	return renderers.effect.Record(list, draw, reason, capacity);
}

}

ReplayCandidate CandidateOf(const BatchHooks::Batch& batch, ReplayScope scope)
{
	const void* effect = nullptr;
	const void* technique = nullptr;
	ReplayCandidate candidate = {};
	candidate.fvf = batch.state.fvf;
	candidate.primitive = batch.state.primitive;
	candidate.stride = batch.geometry.stride;
	candidate.primitives = batch.primitives;
	candidate.blend = batch.state.blend;
	candidate.hasEffect = SpriteBatcher::ReadEffect(batch.state.binding, effect, technique);
	candidate.geometryComplete = batch.geometry.complete;
	candidate.scope = scope;
	return candidate;
}

void CaptureBatch(IDirect3DDevice9* device, const BatchHooks::Batch& batch, CapturedBatch& captured)
{
	ReadTechnique(batch.state.binding, captured);
	const EffectPasses::Pass activePass = EffectPasses::Current();
	captured.passIndex = (captured.effect != nullptr && activePass.effect == captured.effect) ? activePass.passIndex : 0u;
	ReadDeviceState(device, captured);
	captured.state = batch.state;
	captured.stride = batch.geometry.stride;
	captured.vertices.assign(batch.geometry.vertices, batch.geometry.vertices + batch.geometry.vertexBytes);
	captured.indices.assign(batch.geometry.indices, batch.geometry.indices + batch.geometry.indexCount);
	captured.texture = batch.state.texture;
	captured.magnifyLinear = MagnifiesLinearly(captured);
	if (captured.texture != nullptr)
		captured.texture->AddRef();
}

void ReleaseBatch(CapturedBatch& captured)
{
	if (captured.texture != nullptr)
		captured.texture->Release();

	captured.texture = nullptr;
}

bool RecordBatch(const BatchRenderers& renderers, ID3D12GraphicsCommandList* list, const BatchTarget& target, ITextureSource& textures,
	const RegisterSnapshot& registers, const CapturedBatch& captured, char* reason, size_t capacity)
{
	if (captured.effect != nullptr)
		return RecordEffect(renderers, list, target, textures, registers, captured, reason, capacity);

	return RecordFixed(renderers, list, target, textures, captured, reason, capacity);
}

}
