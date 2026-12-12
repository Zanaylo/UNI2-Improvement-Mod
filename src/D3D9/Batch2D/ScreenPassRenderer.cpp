#include "D3D9/Batch2D/ScreenPassRenderer.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Post/Shaders/ScreenPassVertex5.h"

#include <cstdio>
#include <utility>

namespace Batch2D {

namespace {

constexpr UINT kQuadVertices = 4;
constexpr DXGI_FORMAT kEmptySlotFormat = DXGI_FORMAT_B8G8R8A8_UNORM;

D3D12_STATIC_SAMPLER_DESC Sampler(UINT shaderRegister, bool linear)
{
	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = linear ? D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_POINT;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = shaderRegister;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	return sampler;
}

}

bool ScreenPassRenderer::Create(ID3D12Device* device, char* status, size_t capacity)
{
	m_device = device;
	if (m_device == nullptr)
	{
		sprintf_s(status, capacity, "no D3D12 device: the game is not on d3d9on12");
		return false;
	}

	const D3D12_DESCRIPTOR_HEAP_DESC targetHeap = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	if (FAILED(m_device->CreateDescriptorHeap(&targetHeap, __uuidof(ID3D12DescriptorHeap), m_targetHeap.OutVoid())))
	{
		sprintf_s(status, capacity, "the screen pass target heap could not be created");
		return false;
	}

	if (!SelectMemory(0))
	{
		sprintf_s(status, capacity, "the screen pass texture heap could not be created");
		return false;
	}

	return CreateRootSignature(false, status, capacity) && CreateRootSignature(true, status, capacity);
}

bool ScreenPassRenderer::SelectMemory(int set)
{
	if (set < 0 || set >= kMemorySets || m_device == nullptr)
		return false;

	if (!m_sets[set])
	{
		auto memory = std::make_unique<Memory>();
		const D3D12_DESCRIPTOR_HEAP_DESC heap = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kMostPasses * ScreenPassDraw::kTextures,
			D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
		if (FAILED(m_device->CreateDescriptorHeap(&heap, __uuidof(ID3D12DescriptorHeap), memory->textureHeap.OutVoid())))
			return false;

		m_sets[set] = std::move(memory);
	}

	m_memory = m_sets[set].get();
	return true;
}

void ScreenPassRenderer::ReleaseUploads()
{
	if (m_memory != nullptr)
		m_memory->passes = 0;
}

bool ScreenPassRenderer::CreateRootSignature(bool linearFirst, char* status, size_t capacity)
{
	const D3D12_DESCRIPTOR_RANGE textures = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, ScreenPassDraw::kTextures, 0, 0, 0 };
	D3D12_ROOT_PARAMETER parameters[2] = {};
	parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	parameters[0].Constants = { 0, 0, ScreenPassDraw::kConstants };
	parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	parameters[1].DescriptorTable = { 1, &textures };
	parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	const D3D12_STATIC_SAMPLER_DESC samplers[ScreenPassDraw::kTextures] = { Sampler(0, linearFirst), Sampler(1, true),
		Sampler(2, true), Sampler(3, true) };
	const D3D12_ROOT_SIGNATURE_DESC desc = { 2, parameters, ScreenPassDraw::kTextures, samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE };

	ComRef<ID3D12RootSignature>& signature = linearFirst ? m_linearFirst : m_pointFirst;
	const HRESULT result = Batch2D::CreateRootSignature(m_device, desc, signature);
	if (FAILED(result))
		sprintf_s(status, capacity, "the screen pass root signature failed (0x%08lx)", static_cast<unsigned long>(result));

	return SUCCEEDED(result);
}

ID3D12RootSignature* ScreenPassRenderer::RootSignature(bool linearFirst) const
{
	return linearFirst ? m_linearFirst.Get() : m_pointFirst.Get();
}

ID3D12PipelineState* ScreenPassRenderer::Pipeline(const ScreenPassDraw& draw, const D3D12_RESOURCE_DESC& target)
{
	const uint64_t key = draw.shaderKey != 0 ? draw.shaderKey
		: static_cast<uint64_t>(reinterpret_cast<uintptr_t>(draw.pixelShader.pShaderBytecode));
	const UINT sampleCount = target.SampleDesc.Count > 0 ? target.SampleDesc.Count : 1u;

	for (const std::unique_ptr<CachedPipeline>& pipeline : m_pipelines)
	{
		if (pipeline->shaderKey == key && pipeline->format == target.Format &&
			pipeline->sampleCount == sampleCount && pipeline->sampleQuality == target.SampleDesc.Quality &&
			pipeline->linearFirst == draw.linearFirst)
		{
			return pipeline->state.Get();
		}
	}

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = RootSignature(draw.linearFirst);
	desc.VS = { kScreenPassVertex5, sizeof(kScreenPassVertex5) };
	desc.PS = draw.pixelShader;
	desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	desc.SampleMask = UINT_MAX;
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	desc.RasterizerState.DepthClipEnable = FALSE;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = target.Format;
	desc.SampleDesc.Count = sampleCount;
	desc.SampleDesc.Quality = target.SampleDesc.Quality;

	auto made = std::make_unique<CachedPipeline>();
	made->shaderKey = key;
	made->format = target.Format;
	made->sampleCount = sampleCount;
	made->sampleQuality = target.SampleDesc.Quality;
	made->linearFirst = draw.linearFirst;
	if (FAILED(m_device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), made->state.OutVoid())))
		return nullptr;

	m_pipelines.push_back(std::move(made));
	return m_pipelines.back()->state.Get();
}

D3D12_GPU_DESCRIPTOR_HANDLE ScreenPassRenderer::BindTextures(const ScreenPassDraw& draw)
{
	const UINT step = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	const UINT first = m_memory->passes * ScreenPassDraw::kTextures;
	D3D12_CPU_DESCRIPTOR_HANDLE slot = m_memory->textureHeap->GetCPUDescriptorHandleForHeapStart();
	slot.ptr += static_cast<SIZE_T>(first) * step;

	for (ID3D12Resource* texture : draw.textures)
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
		view.Format = texture != nullptr ? texture->GetDesc().Format : kEmptySlotFormat;
		view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		view.Texture2D.MipLevels = 1;
		m_device->CreateShaderResourceView(texture, &view, slot);
		slot.ptr += step;
	}

	D3D12_GPU_DESCRIPTOR_HANDLE table = m_memory->textureHeap->GetGPUDescriptorHandleForHeapStart();
	table.ptr += static_cast<UINT64>(first) * step;
	return table;
}

bool ScreenPassRenderer::Record(ID3D12GraphicsCommandList* list, const ScreenPassDraw& draw, char* status, size_t capacity)
{
	if (m_memory == nullptr || m_memory->passes >= kMostPasses)
	{
		sprintf_s(status, capacity, "more than %u screen passes in one command list", kMostPasses);
		return false;
	}

	const D3D12_RESOURCE_DESC target = draw.target->GetDesc();
	ID3D12PipelineState* pipeline = Pipeline(draw, target);
	if (pipeline == nullptr)
	{
		sprintf_s(status, capacity, "no screen pass pipeline for target format %d", static_cast<int>(target.Format));
		return false;
	}

	const D3D12_GPU_DESCRIPTOR_HANDLE textures = BindTextures(draw);
	const D3D12_CPU_DESCRIPTOR_HANDLE targetView = m_targetHeap->GetCPUDescriptorHandleForHeapStart();
	m_device->CreateRenderTargetView(draw.target, nullptr, targetView);

	const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(target.Width), static_cast<float>(target.Height), 0.0f, 1.0f };
	const D3D12_RECT scissor = { 0, 0, static_cast<LONG>(target.Width), static_cast<LONG>(target.Height) };
	ID3D12DescriptorHeap* heaps[] = { m_memory->textureHeap.Get() };

	list->SetGraphicsRootSignature(RootSignature(draw.linearFirst));
	list->SetPipelineState(pipeline);
	list->SetDescriptorHeaps(1, heaps);
	list->SetGraphicsRoot32BitConstants(0, ScreenPassDraw::kConstants, draw.constants, 0);
	list->SetGraphicsRootDescriptorTable(1, textures);
	list->OMSetRenderTargets(1, &targetView, FALSE, nullptr);
	list->RSSetViewports(1, &viewport);
	list->RSSetScissorRects(1, &scissor);
	list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	list->DrawInstanced(kQuadVertices, 1, 0, 0);
	++m_memory->passes;
	return true;
}

}
