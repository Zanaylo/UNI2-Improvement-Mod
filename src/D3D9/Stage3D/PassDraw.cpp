#include "D3D9/Stage3D/PassDraw.h"

#include "Core/ComRef.h"
#include "D3D9/Batch2D/EffectCalls.h"
#include "D3D9/Batch2D/EffectSampler.h"
#include "D3D9/Batch2D/FixedStateTranslation.h"
#include "D3D9/Batch2D/FvfLayout.h"
#include "D3D9/Stage3D/DepthState.h"
#include "D3D9/Stage3D/EffectPasses.h"
#include "D3D9/Stage3D/IndexSpan.h"
#include "D3D9/Stage3D/StageRules.h"

#include <cstdio>
#include <vector>

namespace Stage3D {

namespace {

constexpr float kAlphaScale = 255.0f;
constexpr UINT kTriangleIndices = 3;
constexpr UINT kLongIndexBytes = 4;
constexpr UINT kShortIndexBytes = 2;

DWORD State(IDirect3DDevice9* device, D3DRENDERSTATETYPE type)
{
	DWORD value = 0;
	device->GetRenderState(type, &value);
	return value;
}

// Effect samplers without a filter use the device's; assuming linear blurred the stage redrawn at 4K, which D3D9 samples with point.
bool MagnifiesLinearly(IDirect3DDevice9* device)
{
	DWORD magnification = 0;
	device->GetSamplerState(0, D3DSAMP_MAGFILTER, &magnification);
	return Batch2D::ToFilter(magnification) != D3D12_FILTER_MIN_MAG_MIP_POINT;
}

template <typename Buffer>
struct UnlockGuard
{
	Buffer* buffer = nullptr;
	~UnlockGuard()
	{
		if (buffer != nullptr)
			buffer->Unlock();
	}
	UnlockGuard(const UnlockGuard&) = delete;
	UnlockGuard& operator=(const UnlockGuard&) = delete;
};

// The game passes the whole node as the vertex range of every submesh: Amaterasu 2 (BBCF) copied 37,728 vertices
// 146 times a frame and ran at 21 FPS on D3D12; the span its indices use is 2% of that.
bool ReadVertices(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, const IndexSpan& span, uint32_t stride,
	std::vector<uint8_t>& vertices, char* reason, size_t capacity)
{
	ComRef<IDirect3DVertexBuffer9> buffer;
	UINT offset = 0;
	UINT streamStride = 0;
	if (FAILED(device->GetStreamSource(0, buffer.Out(), &offset, &streamStride)) || !buffer || streamStride != stride)
	{
		sprintf_s(reason, capacity, "stream 0 has stride %u, the FVF %u", streamStride, stride);
		return false;
	}

	D3DVERTEXBUFFER_DESC desc = {};
	if (FAILED(buffer->GetDesc(&desc)))
	{
		sprintf_s(reason, capacity, "the vertex buffer description could not be read");
		return false;
	}

	const int64_t firstVertex = static_cast<int64_t>(call.baseVertex) + static_cast<int64_t>(span.first);
	if (firstVertex < 0)
	{
		sprintf_s(reason, capacity, "the vertex buffer offset is negative");
		return false;
	}

	const uint64_t first = static_cast<uint64_t>(offset) + static_cast<uint64_t>(firstVertex) * stride;
	const uint64_t bytes = static_cast<uint64_t>(span.count) * stride;
	if (bytes == 0 || first + bytes > desc.Size)
	{
		sprintf_s(reason, capacity, "the vertex range exceeds the vertex buffer");
		return false;
	}

	void* data = nullptr;
	if (FAILED(buffer->Lock(static_cast<UINT>(first), static_cast<UINT>(bytes), &data, D3DLOCK_READONLY)) || data == nullptr)
	{
		sprintf_s(reason, capacity, "the vertex buffer could not be read");
		return false;
	}

	UnlockGuard<IDirect3DVertexBuffer9> unlock{ buffer.Get() };
	vertices.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + bytes);
	return true;
}

bool ReadIndices(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, std::vector<uint32_t>& indices, char* reason,
	size_t capacity)
{
	ComRef<IDirect3DIndexBuffer9> buffer;
	D3DINDEXBUFFER_DESC desc = {};
	if (call.type != D3DPT_TRIANGLELIST || FAILED(device->GetIndices(buffer.Out())) || !buffer || FAILED(buffer->GetDesc(&desc)))
	{
		sprintf_s(reason, capacity, "primitive type %d or no index buffer", static_cast<int>(call.type));
		return false;
	}

	const UINT size = desc.Format == D3DFMT_INDEX32 ? kLongIndexBytes : kShortIndexBytes;
	const uint64_t count = static_cast<uint64_t>(call.primitiveCount) * kTriangleIndices;
	const uint64_t startByte = static_cast<uint64_t>(call.startIndex) * size;
	const uint64_t totalBytes = count * size;
	if (count == 0 || startByte + totalBytes > desc.Size)
	{
		sprintf_s(reason, capacity, "the index range exceeds the index buffer");
		return false;
	}

	void* data = nullptr;
	if (FAILED(buffer->Lock(static_cast<UINT>(startByte), static_cast<UINT>(totalBytes), &data, D3DLOCK_READONLY)) || data == nullptr)
	{
		sprintf_s(reason, capacity, "the index buffer could not be read");
		return false;
	}

	UnlockGuard<IDirect3DIndexBuffer9> unlock{ buffer.Get() };
	indices.resize(static_cast<size_t>(count));
	for (uint64_t index = 0; index < count; ++index)
	{
		const uint32_t value = size == kLongIndexBytes ? static_cast<const uint32_t*>(data)[index] : static_cast<const uint16_t*>(data)[index];
		indices[static_cast<size_t>(index)] = value;
	}

	return true;
}

D3D12_RENDER_TARGET_BLEND_DESC BlendOf(IDirect3DDevice9* device)
{
	Batch2D::GameBlend blend = {};
	blend.operation = State(device, D3DRS_BLENDOP);
	blend.enabled = State(device, D3DRS_ALPHABLENDENABLE);
	blend.source = State(device, D3DRS_SRCBLEND);
	blend.destination = State(device, D3DRS_DESTBLEND);
	blend.separateAlpha = State(device, D3DRS_SEPARATEALPHABLENDENABLE);
	blend.sourceAlpha = State(device, D3DRS_SRCBLENDALPHA);
	blend.destinationAlpha = State(device, D3DRS_DESTBLENDALPHA);
	return Batch2D::ToTargetBlend(blend);
}

D3D12_RECT ScissorOf(IDirect3DDevice9* device, const D3D12_RESOURCE_DESC& target)
{
	RECT scissor = { 0, 0, static_cast<LONG>(target.Width), static_cast<LONG>(target.Height) };
	if (State(device, D3DRS_SCISSORTESTENABLE) != 0)
		device->GetScissorRect(&scissor);

	return { scissor.left, scissor.top, scissor.right, scissor.bottom };
}

bool ReadCopiedGeometry(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, Batch2D::EffectDraw& draw,
	std::vector<uint8_t>& vertices, std::vector<uint32_t>& indices, char* reason, size_t capacity)
{
	if (!ReadIndices(device, call, indices, reason, capacity))
		return false;

	const IndexSpan span = RebaseToSpan(indices);
	if (!ReadVertices(device, call, span, draw.layout.stride, vertices, reason, capacity))
		return false;

	draw.vertices = vertices.data();
	draw.vertexBytes = static_cast<uint32_t>(vertices.size());
	draw.indices = indices.data();
	draw.indexFormat = DXGI_FORMAT_R32_UINT;
	draw.indexCount = static_cast<uint32_t>(indices.size());
	return true;
}

bool ReadStates(IDirect3DDevice9* device, const PassTarget& target, Batch2D::EffectDraw& draw, char* reason, size_t capacity)
{
	draw.alphaTest = State(device, D3DRS_ALPHATESTENABLE) != 0;
	if (draw.alphaTest && State(device, D3DRS_ALPHAFUNC) != D3DCMP_GREATER)
	{
		sprintf_s(reason, capacity, "alpha test function %lu", State(device, D3DRS_ALPHAFUNC));
		return false;
	}

	D3DVIEWPORT9 viewport = {};
	device->GetViewport(&viewport);
	draw.alphaReference = static_cast<float>(State(device, D3DRS_ALPHAREF)) / kAlphaScale;
	draw.blend = BlendOf(device);
	draw.cull = Batch2D::ToCullMode(State(device, D3DRS_CULLMODE));
	draw.depthState = ToDepthState(State(device, D3DRS_ZENABLE), State(device, D3DRS_ZWRITEENABLE), State(device, D3DRS_ZFUNC));
	draw.viewport = Batch2D::GameViewport(viewport);
	draw.screenScale = target.scale != nullptr ? *target.scale : Batch2D::BoundScreenScale();
	draw.scissor = ScissorOf(device, target.colour->GetDesc());
	return true;
}

}

bool RecordPassDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, const PassRenderer& renderer,
	Batch2D::ITextureSource& textures, ID3D12GraphicsCommandList* list, const PassTarget& target, char* reason, size_t capacity)
{
	Batch2D::EffectDraw draw = {};
	DWORD fvf = 0;
	device->GetFVF(&fvf);
	if (!Batch2D::VertexLayoutOf(fvf, draw.layout))
	{
		sprintf_s(reason, capacity, "FVF 0x%lx has no vertex layout", fvf);
		return false;
	}

	const EffectPasses::Pass pass = EffectPasses::Current();
	char technique[48] = {};
	if (pass.effect == nullptr || !EffectCalls::TechniqueName(pass.effect, pass.technique, technique, sizeof(technique)))
	{
		sprintf_s(reason, capacity, "the draw is outside an effect pass");
		return false;
	}

	draw.program = renderer.programs.For(pass.effect, technique, draw.layout.pretransformed, reason, capacity,
		pass.passIndex);
	static thread_local std::vector<uint8_t> vertexConstants;
	static thread_local std::vector<uint8_t> pixelConstants;
	static thread_local std::vector<uint8_t> vertices;
	static thread_local std::vector<uint32_t> indices;
	vertexConstants.clear();
	pixelConstants.clear();
	vertices.clear();
	indices.clear();
	IDirect3DBaseTexture9* texture = nullptr;
	device->GetTexture(0, &texture);
	textures.Hold(texture);
	renderer.registers.Take(device);
	if (draw.program == nullptr ||
		!Batch2D::PackStages(*draw.program, pass.effect, renderer.registers, vertexConstants, pixelConstants, reason, capacity) ||
		!Batch2D::BindSamplers(*draw.program, pass.effect, texture, MagnifiesLinearly(device), textures, draw, reason, capacity))
		return false;

	Batch2D::ResidentGeometry resident = {};
	if (renderer.geometry != nullptr && renderer.geometry->Resolve(device, call, draw.layout.stride, resident))
	{
		draw.resident = &resident;
		draw.indexFormat = resident.indices.Format;
		draw.indexCount = call.primitiveCount * kTriangleIndices;
	}
	else if (!ReadCopiedGeometry(device, call, draw, vertices, indices, reason, capacity))
	{
		return false;
	}

	if (!ReadStates(device, target, draw, reason, capacity))
		return false;

	draw.target = target.colour;
	draw.targetCount = target.colourCount > 0 && target.colourCount <= Batch2D::EffectDraw::kMostTargets ? target.colourCount : 1u;
	for (UINT i = 1; i < draw.targetCount; ++i)
		draw.extraTargets[i - 1] = target.extraColours[i - 1];
	draw.depth = target.depth;
	draw.depthFormat = target.depth != nullptr ? DepthViewFormat(target.depth->GetDesc().Format) : DXGI_FORMAT_UNKNOWN;
	draw.vertexConstants = vertexConstants.data();
	draw.pixelConstants = pixelConstants.data();
	return renderer.renderer.Record(list, draw, reason, capacity);
}

}
