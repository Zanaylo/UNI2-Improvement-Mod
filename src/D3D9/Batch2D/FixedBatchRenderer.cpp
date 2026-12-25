#include "D3D9/Batch2D/FixedBatchRenderer.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Batch2D/ScreenToClip.h"
#include "D3D9/Batch2D/TextureFormat.h"
#include "D3D9/Post/HlslCompiler.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace Batch2D {

namespace {

constexpr const char* kShader = R"(
cbuffer Draw : register(b0)
{
	float4 screenOffset;
	float4 screenScale;
	float alphaReference;
	uint flags;
	float2 halfPixel;
};

Texture2D sprite : register(t0);
SamplerState pointSampler : register(s0);
SamplerState linearSampler : register(s1);
SamplerState magnifySampler : register(s2);

static const uint kAlphaTest = 1;
static const uint kLinear = 2;
static const uint kTextured = 4;
static const uint kMagnify = 8;
static const uint kScaledScreen = 16;

float4 SampleSprite(float2 uv)
{
	if (flags & kLinear)
		return sprite.Sample(linearSampler, uv);

	if (flags & kMagnify)
		return sprite.Sample(magnifySampler, uv);

	return sprite.Sample(pointSampler, uv);
}

struct Vertex
{
	float4 position : POSITION;
	float4 diffuse : COLOR0;
	float4 specular : COLOR1;
	float2 uv : TEXCOORD0;
};

struct Pixel
{
	float4 position : SV_Position;
	float4 diffuse : COLOR0;
	float4 specular : COLOR1;
	float2 uv : TEXCOORD0;
};

Pixel VertexMain(Vertex input)
{
	Pixel output;
	output.position = LinkScreenToClip(input.position, screenOffset, screenScale, halfPixel, (flags & kScaledScreen) != 0);
	output.diffuse = input.diffuse;
	output.specular = input.specular;
	output.uv = input.uv;
	return output;
}

float4 PixelMain(Pixel input) : SV_Target
{
	float4 texel = float4(1.0, 1.0, 1.0, 1.0);
	if (flags & kTextured)
		texel = SampleSprite(input.uv);

	float4 colour = texel * input.diffuse;
	colour.rgb = saturate(colour.rgb + input.specular.rgb);

	if ((flags & kAlphaTest) && !(colour.a > alphaReference))
		discard;

	return colour;
}
)";

constexpr UINT kConstantCount = 12;
constexpr uint32_t kFlagAlphaTest = 1;
constexpr uint32_t kFlagLinear = 2;
constexpr uint32_t kFlagTextured = 4;
constexpr uint32_t kFlagMagnify = 8;
constexpr uint32_t kFlagScaledScreen = 16;
constexpr UINT kVertexDiffuse = 16;
constexpr UINT kVertexSpecular = 20;
constexpr UINT kVertexUv = 24;

D3D12_STATIC_SAMPLER_DESC Sampler(UINT shaderRegister, D3D12_FILTER filter)
{
	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = filter;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = shaderRegister;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	return sampler;
}

void Describe(char* status, size_t capacity, const char* what, HRESULT result)
{
	sprintf_s(status, capacity, "%s (0x%08lx)", what, static_cast<unsigned long>(result));
}

}

bool FixedBatchRenderer::Create(ID3D12Device* device, char* status, size_t capacity)
{
	m_device = device;

	if (m_device == nullptr)
	{
		sprintf_s(status, capacity, "no D3D12 device: the game is not on d3d9on12");
		return false;
	}

	D3D12_DESCRIPTOR_HEAP_DESC targetHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	if (FAILED(m_device->CreateDescriptorHeap(&targetHeap, __uuidof(ID3D12DescriptorHeap), m_targetHeap.OutVoid())))
	{
		sprintf_s(status, capacity, "the descriptor heaps could not be created");
		return false;
	}

	if (!SelectMemory(0))
	{
		sprintf_s(status, capacity, "the upload memory could not be created");
		return false;
	}

	return CreateRootSignature(status, capacity) && CompileShaders(status, capacity);
}

bool FixedBatchRenderer::CreateMemory(Memory& memory)
{
	const D3D12_DESCRIPTOR_HEAP_DESC textureHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kMostDraws,
		D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
	return SUCCEEDED(m_device->CreateDescriptorHeap(&textureHeap, __uuidof(ID3D12DescriptorHeap), memory.textureHeap.OutVoid())) &&
		memory.upload.Create(m_device);
}

bool FixedBatchRenderer::SelectMemory(int set)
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

bool FixedBatchRenderer::CreateRootSignature(char* status, size_t capacity)
{
	D3D12_DESCRIPTOR_RANGE texture = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 };
	D3D12_ROOT_PARAMETER parameters[2] = {};
	parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	parameters[0].Constants = { 0, 0, kConstantCount };
	parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
	parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	parameters[1].DescriptorTable = { 1, &texture };
	parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	const D3D12_STATIC_SAMPLER_DESC samplers[3] = { Sampler(0, D3D12_FILTER_MIN_MAG_MIP_POINT),
		Sampler(1, D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT), Sampler(2, D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT) };
	const D3D12_ROOT_SIGNATURE_DESC desc = { 2, parameters, 3, samplers,
		D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT };

	const HRESULT result = Batch2D::CreateRootSignature(m_device, desc, m_rootSignature);
	if (FAILED(result))
		Describe(status, capacity, "the root signature failed", result);

	return SUCCEEDED(result);
}

bool FixedBatchRenderer::CompileShaders(char* status, size_t capacity)
{
	const HlslCompiler::CompileFn compile = HlslCompiler::Compile();
	if (compile == nullptr)
	{
		sprintf_s(status, capacity, "no d3dcompiler on this system");
		return false;
	}

	ComRef<ID3DBlob> errors;
	const std::string shader = std::string(kScreenToClipHlsl) + kShader;
	HRESULT result = compile(shader.data(), shader.size(), "FixedBatch", nullptr, nullptr, "VertexMain", "vs_5_0", 0, 0,
		m_vertexShader.Out(), errors.Out());
	if (SUCCEEDED(result))
		result = compile(shader.data(), shader.size(), "FixedBatch", nullptr, nullptr, "PixelMain", "ps_5_0", 0, 0, m_pixelShader.Out(),
			errors.Out());

	if (FAILED(result))
		sprintf_s(status, capacity, "the fixed batch shader did not compile: %s",
			errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");

	return SUCCEEDED(result);
}

ID3D12PipelineState* FixedBatchRenderer::Pipeline(const FixedDraw& draw, const D3D12_RESOURCE_DESC& target)
{
	const UINT sampleCount = target.SampleDesc.Count > 0 ? target.SampleDesc.Count : 1u;
	for (const std::unique_ptr<CachedPipeline>& pipeline : m_pipelines)
	{
		if (pipeline->format == target.Format && pipeline->sampleCount == sampleCount &&
			pipeline->sampleQuality == target.SampleDesc.Quality && pipeline->blendIndex == draw.blendIndex &&
			std::memcmp(&pipeline->blend, &draw.blend, sizeof(draw.blend)) == 0)
		{
			return pipeline->state.Get();
		}
	}

	const D3D12_INPUT_ELEMENT_DESC layout[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, kVertexDiffuse, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR", 1, DXGI_FORMAT_B8G8R8A8_UNORM, 0, kVertexSpecular, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, kVertexUv, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = m_rootSignature.Get();
	desc.VS = { m_vertexShader->GetBufferPointer(), m_vertexShader->GetBufferSize() };
	desc.PS = { m_pixelShader->GetBufferPointer(), m_pixelShader->GetBufferSize() };
	desc.BlendState.RenderTarget[0] = draw.blend;
	desc.SampleMask = UINT_MAX;
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	desc.RasterizerState.DepthClipEnable = FALSE;
	desc.InputLayout = { layout, static_cast<UINT>(sizeof(layout) / sizeof(layout[0])) };
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = target.Format;
	desc.SampleDesc.Count = sampleCount;
	desc.SampleDesc.Quality = target.SampleDesc.Quality;

	auto made = std::make_unique<CachedPipeline>();
	made->format = target.Format;
	made->sampleCount = sampleCount;
	made->sampleQuality = target.SampleDesc.Quality;
	made->blendIndex = draw.blendIndex;
	made->blend = draw.blend;
	if (FAILED(m_device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), made->state.OutVoid())))
		return nullptr;

	m_pipelines.push_back(std::move(made));
	return m_pipelines.back()->state.Get();
}

bool FixedBatchRenderer::Upload(const FixedDraw& draw, D3D12_VERTEX_BUFFER_VIEW& vertices, D3D12_INDEX_BUFFER_VIEW& indices)
{
	const UINT indexBytes = draw.indexCount * sizeof(uint16_t);
	uint8_t* mapped = nullptr;
	D3D12_GPU_VIRTUAL_ADDRESS base = 0;
	if (!m_memory->upload.Reserve(draw.vertexBytes + indexBytes, mapped, base))
		return false;

	memcpy(mapped, draw.vertices, draw.vertexBytes);
	memcpy(mapped + draw.vertexBytes, draw.indices, indexBytes);
	vertices = { base, draw.vertexBytes, draw.stride };
	indices = { base + draw.vertexBytes, indexBytes, DXGI_FORMAT_R16_UINT };
	return true;
}

void FixedBatchRenderer::BindTexture(ID3D12Resource* texture)
{
	D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
	view.Format = texture != nullptr ? texture->GetDesc().Format : DXGI_FORMAT_B8G8R8A8_UNORM;
	view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	view.Shader4ComponentMapping = ShaderMappingFor(view.Format);
	view.Texture2D.MipLevels = texture != nullptr ? UINT_MAX : 1;

	D3D12_CPU_DESCRIPTOR_HANDLE slot = m_memory->textureHeap->GetCPUDescriptorHandleForHeapStart();
	slot.ptr += static_cast<SIZE_T>(m_memory->draws) * m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	m_device->CreateShaderResourceView(texture, &view, slot);
}

bool FixedBatchRenderer::Record(ID3D12GraphicsCommandList* list, const FixedDraw& draw, char* status, size_t capacity)
{
	if (IsFull())
	{
		sprintf_s(status, capacity, "more than %u fixed draws in one command list", kMostDraws);
		return false;
	}

	ClockedRecord clocked(*m_clock, list);
	const D3D12_RESOURCE_DESC target = draw.target->GetDesc();
	ID3D12PipelineState* pipeline = Pipeline(draw, target);
	if (pipeline == nullptr)
	{
		sprintf_s(status, capacity, "no pipeline for target format %d", static_cast<int>(target.Format));
		return false;
	}

	clocked.Lap(RecordPhase::Pipeline);
	D3D12_VERTEX_BUFFER_VIEW vertices = {};
	D3D12_INDEX_BUFFER_VIEW indices = {};
	if (!Upload(draw, vertices, indices))
	{
		sprintf_s(status, capacity, "the geometry (%u vertex bytes) does not fit the upload buffer", draw.vertexBytes);
		return false;
	}

	clocked.Lap(RecordPhase::Upload);
	BindTexture(draw.texture);
	const D3D12_CPU_DESCRIPTOR_HANDLE targetView = m_targetHeap->GetCPUDescriptorHandleForHeapStart();
	m_device->CreateRenderTargetView(draw.target, nullptr, targetView);

	const ScreenToClip screen = ScreenToClipFor(draw.viewport, draw.screenScale);
	const uint32_t flags = (draw.alphaTest ? kFlagAlphaTest : 0) | (draw.linear ? kFlagLinear : 0) |
		(draw.magnifyLinear ? kFlagMagnify : 0) | (draw.texture != nullptr ? kFlagTextured : 0) |
		(screen.scaled ? kFlagScaledScreen : 0);
	uint32_t constants[kConstantCount] = {};
	memcpy(&constants[0], screen.offset, sizeof(screen.offset));
	memcpy(&constants[4], screen.scale, sizeof(screen.scale));
	memcpy(&constants[8], &draw.alphaReference, sizeof(draw.alphaReference));
	constants[9] = flags;
	memcpy(&constants[10], screen.halfPixel, sizeof(screen.halfPixel));
	ID3D12DescriptorHeap* heaps[] = { m_memory->textureHeap.Get() };

	list->SetGraphicsRootSignature(m_rootSignature.Get());
	list->SetPipelineState(pipeline);
	list->SetDescriptorHeaps(1, heaps);
	list->SetGraphicsRoot32BitConstants(0, kConstantCount, constants, 0);
	D3D12_GPU_DESCRIPTOR_HANDLE slot = m_memory->textureHeap->GetGPUDescriptorHandleForHeapStart();
	slot.ptr += static_cast<UINT64>(m_memory->draws) * m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	list->SetGraphicsRootDescriptorTable(1, slot);
	list->OMSetRenderTargets(1, &targetView, FALSE, nullptr);
	list->RSSetViewports(1, &draw.viewport);
	list->RSSetScissorRects(1, &draw.scissor);
	list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	list->IASetVertexBuffers(0, 1, &vertices);
	list->IASetIndexBuffer(&indices);
	list->DrawIndexedInstanced(draw.indexCount, 1, 0, 0, 0);
	++m_memory->draws;
	return true;
}

void FixedBatchRenderer::ReleaseUploads()
{
	m_memory->upload.Reset();
	m_memory->draws = 0;
}

}
