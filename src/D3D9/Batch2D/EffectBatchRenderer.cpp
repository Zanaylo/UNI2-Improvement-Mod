#include "D3D9/Batch2D/EffectBatchRenderer.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Batch2D/EffectLink.h"
#include "D3D9/Batch2D/ScreenToClip.h"
#include "D3D9/Batch2D/TextureFormat.h"

#include <cstdio>
#include <cstring>

namespace Batch2D {

namespace {

constexpr UINT kSlots = EffectProgram::kMostSlots;
static_assert(kMostViewTargets == EffectDraw::kMostTargets, "the cached views cover every target a draw can bind");
constexpr UINT kMostElements = 5;
constexpr UINT64 kConstantAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
constexpr UINT kMinimumConstantBytes = 16;
constexpr UINT kShortIndexBytes = 2;
constexpr UINT kLongIndexBytes = 4;

enum RootParameter : UINT
{
	kVertexConstants,
	kPixelConstants,
	kLinkConstants,
	kTextures,
	kSamplers,
	kRootParameterCount,
};

struct InputLayout
{
	D3D12_INPUT_ELEMENT_DESC elements[kMostElements];
	UINT count;
};

UINT64 Aligned(UINT64 bytes)
{
	return (bytes + kConstantAlignment - 1) / kConstantAlignment * kConstantAlignment;
}

UINT ConstantBytes(const StageProgram& stage)
{
	return stage.constantBytes > kMinimumConstantBytes ? stage.constantBytes : kMinimumConstantBytes;
}

UINT IndexBytes(DXGI_FORMAT format)
{
	return format == DXGI_FORMAT_R32_UINT ? kLongIndexBytes : kShortIndexBytes;
}

D3D12_ROOT_PARAMETER ConstantBuffer(D3D12_SHADER_VISIBILITY visibility)
{
	D3D12_ROOT_PARAMETER parameter = {};
	parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	parameter.Descriptor = { 0, 0 };
	parameter.ShaderVisibility = visibility;
	return parameter;
}

D3D12_ROOT_PARAMETER Table(const D3D12_DESCRIPTOR_RANGE* range)
{
	D3D12_ROOT_PARAMETER parameter = {};
	parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	parameter.DescriptorTable = { 1, range };
	parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	return parameter;
}

void Add(InputLayout& input, const char* semantic, UINT index, DXGI_FORMAT format, uint32_t offset)
{
	if (offset != kAbsent)
		input.elements[input.count++] = { semantic, index, format, 0, offset, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
}

InputLayout InputOf(const VertexLayout& layout)
{
	InputLayout input = {};
	Add(input, "POSITION", 0, layout.positionFormat, 0);
	Add(input, "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, layout.normalOffset);
	Add(input, "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, layout.diffuseOffset);
	Add(input, "COLOR", 1, DXGI_FORMAT_B8G8R8A8_UNORM, layout.specularOffset);
	Add(input, "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, layout.uvOffset);
	return input;
}

D3D12_CPU_DESCRIPTOR_HANDLE Offset(D3D12_CPU_DESCRIPTOR_HANDLE handle, UINT steps, UINT step)
{
	handle.ptr += static_cast<SIZE_T>(steps) * step;
	return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE Offset(D3D12_GPU_DESCRIPTOR_HANDLE handle, UINT steps, UINT step)
{
	handle.ptr += static_cast<UINT64>(steps) * step;
	return handle;
}

}

bool EffectBatchRenderer::Create(ID3D12Device* device, char* status, size_t capacity)
{
	ForgetTargetViews();
	m_device = device;
	if (m_device == nullptr)
	{
		sprintf_s(status, capacity, "no D3D12 device: the game is not on d3d9on12");
		return false;
	}

	m_srvStep = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	m_samplerStep = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
	m_rtvStep = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

	const D3D12_DESCRIPTOR_HEAP_DESC targetHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, EffectDraw::kMostTargets, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	const D3D12_DESCRIPTOR_HEAP_DESC depthHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	if (FAILED(m_device->CreateDescriptorHeap(&targetHeap, __uuidof(ID3D12DescriptorHeap), m_targetHeap.OutVoid())) ||
		FAILED(m_device->CreateDescriptorHeap(&depthHeap, __uuidof(ID3D12DescriptorHeap), m_depthHeap.OutVoid())))
	{
		sprintf_s(status, capacity, "the effect descriptor heaps could not be created");
		return false;
	}

	if (!SelectMemory(0))
	{
		sprintf_s(status, capacity, "the effect upload memory could not be created");
		return false;
	}

	const D3D12_DESCRIPTOR_RANGE textures = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kSlots, 0, 0, 0 };
	const D3D12_DESCRIPTOR_RANGE samplers = { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, kSlots, 0, 0, 0 };
	D3D12_ROOT_PARAMETER parameters[kRootParameterCount] = {};
	parameters[kVertexConstants] = ConstantBuffer(D3D12_SHADER_VISIBILITY_VERTEX);
	parameters[kPixelConstants] = ConstantBuffer(D3D12_SHADER_VISIBILITY_PIXEL);
	parameters[kLinkConstants].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	parameters[kLinkConstants].Constants = { kLinkRegister, 0, kLinkConstantCount };
	parameters[kLinkConstants].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
	parameters[kTextures] = Table(&textures);
	parameters[kSamplers] = Table(&samplers);

	const D3D12_ROOT_SIGNATURE_DESC desc = { kRootParameterCount, parameters, 0, nullptr,
		D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT };
	const HRESULT result = CreateRootSignature(m_device, desc, m_rootSignature);
	if (FAILED(result))
		sprintf_s(status, capacity, "the effect root signature failed (0x%08lx)", static_cast<unsigned long>(result));

	return SUCCEEDED(result);
}

bool EffectBatchRenderer::CreateMemory(Memory& memory)
{
	const D3D12_DESCRIPTOR_HEAP_DESC textureHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSlots * kMostDraws,
		D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
	const D3D12_DESCRIPTOR_HEAP_DESC samplerHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, kSlots * SamplerTables::kMostTables,
		D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
	return SUCCEEDED(m_device->CreateDescriptorHeap(&textureHeap, __uuidof(ID3D12DescriptorHeap), memory.textureHeap.OutVoid())) &&
		SUCCEEDED(m_device->CreateDescriptorHeap(&samplerHeap, __uuidof(ID3D12DescriptorHeap), memory.samplerHeap.OutVoid())) &&
		memory.upload.Create(m_device);
}

bool EffectBatchRenderer::SelectMemory(int set)
{
	if (set < 0 || set >= kMemorySets || m_device == nullptr)
		return false;

	if (!m_sets[set])
	{
		auto memory = std::make_unique<Memory>();
		if (!CreateMemory(*memory))
			return false;

		m_sets[set] = std::move(memory);
	}

	m_memory = m_sets[set].get();
	return true;
}

ID3D12PipelineState* EffectBatchRenderer::Pipeline(const EffectDraw& draw, const D3D12_RESOURCE_DESC& target, char* status, size_t capacity)
{
	const EffectPipelineKey key = EffectPipelineKeyOf(draw, target);
	for (const std::unique_ptr<CachedPipeline>& cached : m_pipelines)
	{
		if (SamePipeline(cached->key, key))
			return cached->state.Get();
	}

	const InputLayout input = InputOf(draw.layout);
	const StageProgram& vertex = draw.program->Vertex();
	const StageProgram& pixel = draw.program->Pixel();
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = m_rootSignature.Get();
	desc.VS = { vertex.code->GetBufferPointer(), vertex.code->GetBufferSize() };
	desc.PS = { pixel.code->GetBufferPointer(), pixel.code->GetBufferSize() };
	desc.BlendState.RenderTarget[0] = draw.blend;
	desc.SampleMask = UINT_MAX;
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = draw.cull;
	desc.RasterizerState.DepthClipEnable = draw.layout.pretransformed ? FALSE : TRUE;
	desc.DepthStencilState = draw.depth != nullptr ? draw.depthState : D3D12_DEPTH_STENCIL_DESC{};
	desc.DSVFormat = draw.depth != nullptr ? draw.depthFormat : DXGI_FORMAT_UNKNOWN;
	desc.InputLayout = { input.elements, input.count };
	const UINT targetCount = draw.targetCount > 0 && draw.targetCount <= EffectDraw::kMostTargets ? draw.targetCount : 1u;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.NumRenderTargets = targetCount;
	desc.RTVFormats[0] = target.Format;
	for (UINT i = 1; i < targetCount; ++i)
	{
		ID3D12Resource* extra = draw.extraTargets[i - 1];
		desc.RTVFormats[i] = extra != nullptr ? extra->GetDesc().Format : DXGI_FORMAT_UNKNOWN;
	}
	desc.SampleDesc = target.SampleDesc;

	auto made = std::make_unique<CachedPipeline>();
	made->key = key;
	const HRESULT result = m_device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), made->state.OutVoid());
	if (FAILED(result))
	{
		sprintf_s(status, capacity, "the effect pipeline failed (0x%08lx)", static_cast<unsigned long>(result));
		return nullptr;
	}

	m_pipelines.push_back(std::move(made));
	return m_pipelines.back()->state.Get();
}

bool EffectBatchRenderer::Upload(const EffectDraw& draw, D3D12_VERTEX_BUFFER_VIEW& vertices, D3D12_INDEX_BUFFER_VIEW& indices,
	D3D12_GPU_VIRTUAL_ADDRESS& vertexConstants, D3D12_GPU_VIRTUAL_ADDRESS& pixelConstants)
{
	const UINT vertexBytes = draw.resident != nullptr ? 0 : draw.vertexBytes;
	const UINT indexBytes = draw.resident != nullptr ? 0 : draw.indexCount * IndexBytes(draw.indexFormat);
	const UINT vertexConstantBytes = ConstantBytes(draw.program->Vertex());
	const UINT pixelConstantBytes = ConstantBytes(draw.program->Pixel());
	const UINT64 vertexConstantsAt = Aligned(vertexBytes + indexBytes);
	const UINT64 pixelConstantsAt = Aligned(vertexConstantsAt + vertexConstantBytes);
	const UINT64 total = pixelConstantsAt + Aligned(pixelConstantBytes);

	uint8_t* mapped = nullptr;
	D3D12_GPU_VIRTUAL_ADDRESS base = 0;
	if (!m_memory->upload.Reserve(total, mapped, base))
		return false;

	const UINT vsBytes = draw.program->Vertex().constantBytes;
	const UINT psBytes = draw.program->Pixel().constantBytes;
	if (draw.resident == nullptr)
	{
		memcpy(mapped, draw.vertices, vertexBytes);
		memcpy(mapped + vertexBytes, draw.indices, indexBytes);
	}
	if (vsBytes != 0)
		memcpy(mapped + vertexConstantsAt, draw.vertexConstants, vsBytes);
	if (vsBytes < vertexConstantBytes)
		memset(mapped + vertexConstantsAt + vsBytes, 0, vertexConstantBytes - vsBytes);

	if (psBytes != 0)
		memcpy(mapped + pixelConstantsAt, draw.pixelConstants, psBytes);
	if (psBytes < pixelConstantBytes)
		memset(mapped + pixelConstantsAt + psBytes, 0, pixelConstantBytes - psBytes);

	vertices = draw.resident != nullptr ? draw.resident->vertices : D3D12_VERTEX_BUFFER_VIEW{ base, vertexBytes, draw.layout.stride };
	indices = draw.resident != nullptr ? draw.resident->indices : D3D12_INDEX_BUFFER_VIEW{ base + vertexBytes, indexBytes, draw.indexFormat };
	vertexConstants = base + vertexConstantsAt;
	pixelConstants = base + pixelConstantsAt;
	m_lastVertexConstants = mapped + vertexConstantsAt;
	m_lastVertexSource = draw.vertexConstants;
	m_lastVertexConstantBytes = draw.program->Vertex().constantBytes;
	return true;
}

void EffectBatchRenderer::BindTextures(const EffectDraw& draw)
{
	D3D12_CPU_DESCRIPTOR_HANDLE texture = Offset(m_memory->textureHeap->GetCPUDescriptorHandleForHeapStart(), m_memory->draws * kSlots,
		m_srvStep);

	const UINT textureCount = draw.textureCount < kSlots ? draw.textureCount : kSlots;
	for (UINT slot = 0; slot < textureCount; ++slot)
	{
		ID3D12Resource* resource = draw.textures[slot];
		D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
		view.Format = resource != nullptr ? resource->GetDesc().Format : DXGI_FORMAT_R8G8B8A8_UNORM;
		view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		view.Shader4ComponentMapping = ShaderMappingFor(view.Format);
		view.Texture2D.MipLevels = resource != nullptr ? UINT_MAX : 1;

		m_device->CreateShaderResourceView(resource, &view, texture);
		texture.ptr += m_srvStep;
	}
}

int EffectBatchRenderer::BindSamplers(const EffectDraw& draw)
{
	bool added = false;
	const int table = m_memory->samplers.Find(draw.samplers, added);
	if (!added)
		return table;

	D3D12_CPU_DESCRIPTOR_HANDLE sampler = Offset(m_memory->samplerHeap->GetCPUDescriptorHandleForHeapStart(), table * kSlots, m_samplerStep);
	for (UINT slot = 0; slot < kSlots; ++slot)
	{
		m_device->CreateSampler(&draw.samplers[slot], sampler);
		sampler.ptr += m_samplerStep;
	}

	return table;
}

void EffectBatchRenderer::WriteDepthView(const EffectDraw& draw)
{
	D3D12_DEPTH_STENCIL_VIEW_DESC view = {};
	view.Format = draw.depthFormat;
	view.ViewDimension = draw.depth->GetDesc().SampleDesc.Count > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
	m_device->CreateDepthStencilView(draw.depth, &view, m_depthHeap->GetCPUDescriptorHandleForHeapStart());
}

// Bridge Night (BBCF) rewrote the same RTV and DSV for each of its 751 stage draws a tick: 0.5 ms of the frame.
void EffectBatchRenderer::WriteTargetViews(const EffectDraw& draw, UINT targetCount)
{
	TargetViews wanted = {};
	wanted.targets[0] = draw.target;
	for (UINT i = 1; i < targetCount; ++i)
		wanted.targets[i] = draw.extraTargets[i - 1];
	wanted.targetCount = targetCount;
	wanted.depth = draw.depth;
	wanted.depthFormat = draw.depth != nullptr ? draw.depthFormat : DXGI_FORMAT_UNKNOWN;
	if (m_viewsWritten && SameTargetViews(m_views, wanted))
		return;

	const D3D12_CPU_DESCRIPTOR_HANDLE targetView = m_targetHeap->GetCPUDescriptorHandleForHeapStart();
	m_device->CreateRenderTargetView(draw.target, nullptr, targetView);
	for (UINT i = 1; i < targetCount; ++i)
	{
		const D3D12_CPU_DESCRIPTOR_HANDLE slot = Offset(targetView, i, m_rtvStep);
		if (draw.extraTargets[i - 1] != nullptr)
		{
			m_device->CreateRenderTargetView(draw.extraTargets[i - 1], nullptr, slot);
		}
		else
		{
			D3D12_RENDER_TARGET_VIEW_DESC empty = {};
			empty.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			empty.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
			m_device->CreateRenderTargetView(nullptr, &empty, slot);
		}
	}

	if (draw.depth != nullptr)
		WriteDepthView(draw);

	m_views = wanted;
	for (UINT i = 0; i < kMostViewTargets; ++i)
		m_viewsHeld[i] = ComRef<ID3D12Resource>::Share(wanted.targets[i]);
	m_viewsHeld[kMostViewTargets] = ComRef<ID3D12Resource>::Share(wanted.depth);
	m_viewsWritten = true;
}

void EffectBatchRenderer::ForgetTargetViews()
{
	m_viewsWritten = false;
	for (ComRef<ID3D12Resource>& held : m_viewsHeld)
		held.Reset();
}

bool EffectBatchRenderer::Record(ID3D12GraphicsCommandList* list, const EffectDraw& draw, char* status, size_t capacity)
{
	if (m_memory->draws >= kMostDraws)
	{
		sprintf_s(status, capacity, "more than %u effect draws in one command list", kMostDraws);
		return false;
	}

	ClockedRecord clocked(*m_clock, list);
	const D3D12_RESOURCE_DESC target = draw.target->GetDesc();
	ID3D12PipelineState* pipeline = Pipeline(draw, target, status, capacity);
	if (pipeline == nullptr)
		return false;

	clocked.Lap(RecordPhase::Pipeline);
	D3D12_VERTEX_BUFFER_VIEW vertices = {};
	D3D12_INDEX_BUFFER_VIEW indices = {};
	D3D12_GPU_VIRTUAL_ADDRESS vertexConstants = 0;
	D3D12_GPU_VIRTUAL_ADDRESS pixelConstants = 0;
	if (!Upload(draw, vertices, indices, vertexConstants, pixelConstants))
	{
		sprintf_s(status, capacity, "the effect geometry (%u vertex bytes) does not fit the upload buffer", draw.vertexBytes);
		return false;
	}

	clocked.Lap(RecordPhase::Upload);
	const int samplerTable = BindSamplers(draw);
	if (samplerTable == SamplerTables::kFull)
	{
		sprintf_s(status, capacity, "more than %d sampler sets in one command list", SamplerTables::kMostTables);
		return false;
	}

	BindTextures(draw);
	const UINT targetCount = draw.targetCount > 0 && draw.targetCount <= EffectDraw::kMostTargets ? draw.targetCount : 1u;
	WriteTargetViews(draw, targetCount);
	const D3D12_CPU_DESCRIPTOR_HANDLE targetView = m_targetHeap->GetCPUDescriptorHandleForHeapStart();
	const D3D12_CPU_DESCRIPTOR_HANDLE depthView = m_depthHeap->GetCPUDescriptorHandleForHeapStart();

	const ScreenToClip screen = ScreenToClipFor(draw.viewport, draw.screenScale);
	uint32_t constants[kLinkConstantCount] = {};
	memcpy(&constants[0], screen.offset, sizeof(screen.offset));
	memcpy(&constants[4], screen.scale, sizeof(screen.scale));
	memcpy(&constants[8], screen.halfPixel, sizeof(screen.halfPixel));
	memcpy(&constants[10], &draw.alphaReference, sizeof(draw.alphaReference));
	constants[11] = (draw.alphaTest ? kLinkAlphaTest : 0) | (screen.scaled ? kLinkScaledScreen : 0);

	ID3D12DescriptorHeap* heaps[] = { m_memory->textureHeap.Get(), m_memory->samplerHeap.Get() };
	list->SetGraphicsRootSignature(m_rootSignature.Get());
	list->SetPipelineState(pipeline);
	list->SetDescriptorHeaps(2, heaps);
	list->SetGraphicsRootConstantBufferView(kVertexConstants, vertexConstants);
	list->SetGraphicsRootConstantBufferView(kPixelConstants, pixelConstants);
	list->SetGraphicsRoot32BitConstants(kLinkConstants, kLinkConstantCount, constants, 0);
	list->SetGraphicsRootDescriptorTable(kTextures,
		Offset(m_memory->textureHeap->GetGPUDescriptorHandleForHeapStart(), m_memory->draws * kSlots, m_srvStep));
	list->SetGraphicsRootDescriptorTable(kSamplers,
		Offset(m_memory->samplerHeap->GetGPUDescriptorHandleForHeapStart(), samplerTable * kSlots, m_samplerStep));
	list->OMSetRenderTargets(targetCount, &targetView, TRUE, draw.depth != nullptr ? &depthView : nullptr);
	list->RSSetViewports(1, &draw.viewport);
	list->RSSetScissorRects(1, &draw.scissor);
	list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	list->IASetVertexBuffers(0, 1, &vertices);
	list->IASetIndexBuffer(&indices);
	const UINT startIndex = draw.resident != nullptr ? draw.resident->startIndex : 0;
	const INT baseVertex = draw.resident != nullptr ? draw.resident->baseVertex : 0;
	list->DrawIndexedInstanced(draw.indexCount, 1, startIndex, baseVertex, 0);
	++m_memory->draws;
	return true;
}

void EffectBatchRenderer::ReleaseUploads()
{
	ForgetTargetViews();
	m_memory->upload.Reset();
	m_memory->samplers.Reset();
	m_memory->draws = 0;
}

}
