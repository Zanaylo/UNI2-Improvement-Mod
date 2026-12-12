#include "D3D9/Overlay12/OverlayRenderer.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Post/HlslCompiler.h"
#include "D3D9/Present12/ResourceBarrier.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace Overlay12 {

namespace {

constexpr DXGI_FORMAT kTargetFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
constexpr UINT kConstantCount = 16;

constexpr const char* kShader = R"(
cbuffer OverlayConstants : register(b0)
{
	row_major float4x4 mvp;
};

Texture2D sprite : register(t0);
SamplerState linearClamp : register(s0);

struct Vertex
{
	float2 pos : POSITION;
	float2 uv : TEXCOORD0;
	float4 colour : COLOR0;
};

struct Pixel
{
	float4 pos : SV_Position;
	float2 uv : TEXCOORD0;
	float4 colour : COLOR0;
};

Pixel VertexMain(Vertex input)
{
	Pixel output;
	output.pos = mul(float4(input.pos, 0.0, 1.0), mvp);
	output.uv = input.uv;
	output.colour = input.colour;
	return output;
}

float4 PixelMain(Pixel input) : SV_Target
{
	return sprite.Sample(linearClamp, input.uv) * input.colour;
}
)";

D3D12_RENDER_TARGET_BLEND_DESC BlendFor(OverlayBlend blend)
{
	D3D12_RENDER_TARGET_BLEND_DESC desc = {};
	desc.BlendEnable = TRUE;
	desc.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

	switch (blend)
	{
	case OverlayBlend::Additive:
		desc.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		desc.DestBlend = D3D12_BLEND_ONE;
		desc.BlendOp = D3D12_BLEND_OP_ADD;
		desc.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
		desc.DestBlendAlpha = D3D12_BLEND_ONE;
		desc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		return desc;

	case OverlayBlend::Subtractive:
		desc.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		desc.DestBlend = D3D12_BLEND_ONE;
		desc.BlendOp = D3D12_BLEND_OP_REV_SUBTRACT;
		desc.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
		desc.DestBlendAlpha = D3D12_BLEND_ONE;
		desc.BlendOpAlpha = D3D12_BLEND_OP_REV_SUBTRACT;
		return desc;

	case OverlayBlend::Premultiplied:
		desc.SrcBlend = D3D12_BLEND_ONE;
		desc.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		desc.BlendOp = D3D12_BLEND_OP_ADD;
		desc.SrcBlendAlpha = D3D12_BLEND_ONE;
		desc.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		desc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		return desc;

	case OverlayBlend::ImGui:
		desc.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		desc.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		desc.BlendOp = D3D12_BLEND_OP_ADD;
		desc.SrcBlendAlpha = D3D12_BLEND_ONE;
		desc.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		desc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		return desc;

	case OverlayBlend::Normal:
	default:
		desc.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		desc.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		desc.BlendOp = D3D12_BLEND_OP_ADD;
		desc.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
		desc.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		desc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		return desc;
	}
}

bool SameRect(const D3D12_RECT& a, const D3D12_RECT& b)
{
	return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

}

bool OverlayRenderer::Create(ID3D12Device* device, char* status, size_t capacity)
{
	Release();

	if (device == nullptr)
	{
		sprintf_s(status, capacity, "no D3D12 device");
		return false;
	}

	m_device = device;
	m_srvStep = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

	const D3D12_DESCRIPTOR_HEAP_DESC rtvDesc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	if (FAILED(m_device->CreateDescriptorHeap(&rtvDesc, __uuidof(ID3D12DescriptorHeap), m_rtvHeap.OutVoid())))
	{
		sprintf_s(status, capacity, "the overlay RTV heap could not be created");
		Release();
		return false;
	}

	if (!CreateRootSignature(status, capacity) || !CreatePipelines(status, capacity))
	{
		Release();
		return false;
	}

	for (int i = 0; i < kMemorySets; ++i)
	{
		m_sets[i] = std::make_unique<Memory>();
		if (!CreateMemory(*m_sets[i]))
		{
			sprintf_s(status, capacity, "the overlay upload memory could not be created");
			Release();
			return false;
		}
	}

	return true;
}

void OverlayRenderer::Release()
{
	m_textures.clear();
	m_whiteTexture.Reset();

	for (std::unique_ptr<Memory>& set : m_sets)
		set.reset();

	for (ComRef<ID3D12PipelineState>& pipeline : m_pipelines)
		pipeline.Reset();

	m_rtvHeap.Reset();
	m_rootSignature.Reset();
	m_device = nullptr;
	m_srvStep = 0;
}

bool OverlayRenderer::CreateRootSignature(char* status, size_t capacity)
{
	const D3D12_DESCRIPTOR_RANGE textureRange = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 };

	D3D12_ROOT_PARAMETER params[2] = {};
	params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	params[0].Constants = { 0, 0, kConstantCount };
	params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[1].DescriptorTable = { 1, &textureRange };
	params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	const D3D12_ROOT_SIGNATURE_DESC desc = {
		2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
	};

	const HRESULT result = Batch2D::CreateRootSignature(m_device, desc, m_rootSignature);
	if (FAILED(result))
		sprintf_s(status, capacity, "the overlay root signature failed (0x%08lx)", static_cast<unsigned long>(result));

	return SUCCEEDED(result);
}

bool OverlayRenderer::CreatePipelines(char* status, size_t capacity)
{
	const HlslCompiler::CompileFn compile = HlslCompiler::Compile();
	if (compile == nullptr)
	{
		sprintf_s(status, capacity, "d3dcompiler_47.dll is unavailable");
		return false;
	}

	ComRef<ID3DBlob> vs;
	ComRef<ID3DBlob> ps;
	ComRef<ID3DBlob> errors;
	const size_t length = std::strlen(kShader);

	if (FAILED(compile(kShader, length, "Overlay12", nullptr, nullptr, "VertexMain", "vs_5_0", 0, 0,
			vs.Out(), errors.Out())) ||
		FAILED(compile(kShader, length, "Overlay12", nullptr, nullptr, "PixelMain", "ps_5_0", 0, 0,
			ps.Out(), errors.Out())))
	{
		const char* message = errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compile failed";
		sprintf_s(status, capacity, "the overlay shader could not be compiled: %s", message);
		return false;
	}

	const D3D12_INPUT_ELEMENT_DESC layout[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(OverlayVertex, x), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(OverlayVertex, u), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, offsetof(OverlayVertex, bgra), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = m_rootSignature.Get();
	desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	desc.SampleMask = UINT_MAX;
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	desc.RasterizerState.DepthClipEnable = FALSE;
	desc.InputLayout = { layout, static_cast<UINT>(sizeof(layout) / sizeof(layout[0])) };
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = kTargetFormat;
	desc.SampleDesc.Count = 1;

	for (size_t i = 0; i < static_cast<size_t>(OverlayBlend::Count); ++i)
	{
		desc.BlendState.RenderTarget[0] = BlendFor(static_cast<OverlayBlend>(i));
		const HRESULT result = m_device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState),
			m_pipelines[i].OutVoid());

		if (FAILED(result))
		{
			sprintf_s(status, capacity, "overlay pipeline %zu failed (0x%08lx)", i, static_cast<unsigned long>(result));
			return false;
		}
	}

	return true;
}

bool OverlayRenderer::CreateMemory(Memory& memory)
{
	const D3D12_DESCRIPTOR_HEAP_DESC desc = {
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		kMostTexturesPerFrame,
		D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
		0
	};

	return SUCCEEDED(m_device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), memory.srvHeap.OutVoid())) &&
		memory.upload.Create(m_device);
}

void OverlayRenderer::BeginSlot(int slot)
{
	if (slot < 0 || slot >= kMemorySets || !m_sets[slot])
		return;

	Memory& memory = *m_sets[slot];
	memory.retired.clear();
	memory.upload.Reset();
	memory.boundSlot.clear();
	memory.nextDescriptor = 0;
}

bool OverlayRenderer::EnsureWhiteTexture(ID3D12GraphicsCommandList* list, int slot)
{
	if (m_whiteTexture)
		return true;

	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = 1;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
	UINT rows = 0;
	UINT64 rowBytes = 0;
	UINT64 totalBytes = 0;
	m_device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &rowBytes, &totalBytes);

	ComRef<ID3D12Resource> texture;
	ComRef<ID3D12Resource> staging;
	if (FAILED(Batch2D::CreateTexture(m_device, desc, D3D12_RESOURCE_STATE_COPY_DEST, texture)) ||
		FAILED(Batch2D::CreateBuffer(m_device, D3D12_HEAP_TYPE_UPLOAD, totalBytes, D3D12_RESOURCE_STATE_GENERIC_READ, staging)))
	{
		return false;
	}

	uint8_t* mapped = nullptr;
	if (FAILED(staging->Map(0, nullptr, reinterpret_cast<void**>(&mapped))))
		return false;

	const uint32_t white = 0xFFFFFFFFu;
	std::memcpy(mapped + footprint.Offset, &white, sizeof(white));
	staging->Unmap(0, nullptr);

	D3D12_TEXTURE_COPY_LOCATION dst = {};
	dst.pResource = texture.Get();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

	D3D12_TEXTURE_COPY_LOCATION src = {};
	src.pResource = staging.Get();
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = footprint;

	list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
	const D3D12_RESOURCE_BARRIER barrier = Transition(texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	list->ResourceBarrier(1, &barrier);

	m_whiteTexture = std::move(texture);
	m_sets[slot]->retired.push_back(std::move(staging));
	return true;
}

bool OverlayRenderer::UploadTexture(ID3D12GraphicsCommandList* list, int slot, const TextureUploadData& upload)
{
	if (m_device == nullptr || list == nullptr || slot < 0 || slot >= kMemorySets || !m_sets[slot] ||
		upload.id == 0 || upload.width == 0 || upload.height == 0 || upload.format == DXGI_FORMAT_UNKNOWN ||
		upload.rows == 0 || upload.rowBytes == 0 ||
		upload.pixels.size() < static_cast<size_t>(upload.rows) * upload.rowBytes)
	{
		return false;
	}

	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = upload.width;
	desc.Height = upload.height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = upload.format;
	desc.SampleDesc.Count = 1;

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
	UINT rows = 0;
	UINT64 rowBytes = 0;
	UINT64 totalBytes = 0;
	m_device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &rowBytes, &totalBytes);
	if (totalBytes == 0 || totalBytes == UINT64_MAX)
		return false;

	const auto existing = m_textures.find(upload.id);
	bool reusing = false;
	ComRef<ID3D12Resource> texture;
	if (existing != m_textures.end() && existing->second)
	{
		const D3D12_RESOURCE_DESC cur = existing->second->GetDesc();
		if (cur.Width == desc.Width && cur.Height == desc.Height && cur.Format == desc.Format)
		{
			texture = ComRef<ID3D12Resource>::Share(existing->second.Get());
			reusing = true;
		}
	}

	ComRef<ID3D12Resource> staging;
	if ((!reusing && FAILED(Batch2D::CreateTexture(m_device, desc, D3D12_RESOURCE_STATE_COPY_DEST, texture))) ||
		FAILED(Batch2D::CreateBuffer(m_device, D3D12_HEAP_TYPE_UPLOAD, totalBytes, D3D12_RESOURCE_STATE_GENERIC_READ, staging)))
	{
		return false;
	}

	uint8_t* mapped = nullptr;
	const D3D12_RANGE nothingRead = { 0, 0 };
	if (FAILED(staging->Map(0, &nothingRead, reinterpret_cast<void**>(&mapped))))
		return false;

	const UINT copyRows = rows < upload.rows ? rows : upload.rows;
	const size_t copyBytes = static_cast<size_t>(rowBytes < upload.rowBytes ? rowBytes : upload.rowBytes);

	for (UINT row = 0; row < copyRows; ++row)
	{
		std::memcpy(mapped + footprint.Offset + static_cast<size_t>(row) * footprint.Footprint.RowPitch,
			upload.pixels.data() + static_cast<size_t>(row) * upload.rowBytes, copyBytes);
	}

	staging->Unmap(0, nullptr);

	if (reusing)
	{
		const D3D12_RESOURCE_BARRIER toCopy = Transition(texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
			D3D12_RESOURCE_STATE_COPY_DEST);
		list->ResourceBarrier(1, &toCopy);
	}

	D3D12_TEXTURE_COPY_LOCATION dst = {};
	dst.pResource = texture.Get();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

	D3D12_TEXTURE_COPY_LOCATION src = {};
	src.pResource = staging.Get();
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = footprint;

	list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
	const D3D12_RESOURCE_BARRIER barrier = Transition(texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	list->ResourceBarrier(1, &barrier);

	if (!reusing)
	{
		if (existing != m_textures.end())
			m_sets[slot]->retired.push_back(std::move(existing->second));
		m_textures[upload.id] = std::move(texture);
	}
	m_sets[slot]->retired.push_back(std::move(staging));
	return true;
}

bool OverlayRenderer::UpdateTextureRect(ID3D12GraphicsCommandList* list, int slot, const TextureSubUpload& update)
{
	if (m_device == nullptr || list == nullptr || slot < 0 || slot >= kMemorySets || !m_sets[slot] ||
		update.width == 0 || update.height == 0 || update.rowBytes == 0 ||
		update.pixels.size() < static_cast<size_t>(update.height) * update.rowBytes)
	{
		return false;
	}

	const auto it = m_textures.find(update.id);
	if (it == m_textures.end() || !it->second)
		return false;

	ID3D12Resource* const texture = it->second.Get();
	const D3D12_RESOURCE_DESC texDesc = texture->GetDesc();

	if (update.x + update.width > texDesc.Width || update.y + update.height > texDesc.Height)
		return false;

	D3D12_RESOURCE_DESC subDesc = texDesc;
	subDesc.Width = update.width;
	subDesc.Height = update.height;

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
	UINT rows = 0;
	UINT64 rowBytes = 0;
	UINT64 totalBytes = 0;
	m_device->GetCopyableFootprints(&subDesc, 0, 1, 0, &footprint, &rows, &rowBytes, &totalBytes);

	ComRef<ID3D12Resource> staging;
	if (FAILED(Batch2D::CreateBuffer(m_device, D3D12_HEAP_TYPE_UPLOAD, totalBytes, D3D12_RESOURCE_STATE_GENERIC_READ, staging)))
		return false;

	uint8_t* mapped = nullptr;
	if (FAILED(staging->Map(0, nullptr, reinterpret_cast<void**>(&mapped))))
		return false;

	const UINT copyRows = rows < update.height ? rows : update.height;
	const size_t copyBytes = static_cast<size_t>(rowBytes < update.rowBytes ? rowBytes : update.rowBytes);

	for (UINT row = 0; row < copyRows; ++row)
	{
		std::memcpy(mapped + footprint.Offset + static_cast<size_t>(row) * footprint.Footprint.RowPitch,
			update.pixels.data() + static_cast<size_t>(row) * update.rowBytes, copyBytes);
	}

	staging->Unmap(0, nullptr);

	const D3D12_RESOURCE_BARRIER toCopy = Transition(texture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
		D3D12_RESOURCE_STATE_COPY_DEST);
	list->ResourceBarrier(1, &toCopy);

	D3D12_TEXTURE_COPY_LOCATION dst = {};
	dst.pResource = texture;
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

	D3D12_TEXTURE_COPY_LOCATION src = {};
	src.pResource = staging.Get();
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = footprint;

	list->CopyTextureRegion(&dst, update.x, update.y, 0, &src, nullptr);

	const D3D12_RESOURCE_BARRIER toRead = Transition(texture, D3D12_RESOURCE_STATE_COPY_DEST,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	list->ResourceBarrier(1, &toRead);

	m_sets[slot]->retired.push_back(std::move(staging));
	return true;
}

void OverlayRenderer::RetireTexture(int slot, uint64_t id)
{
	const auto it = m_textures.find(id);
	if (it == m_textures.end())
		return;

	if (slot >= 0 && slot < kMemorySets && m_sets[slot])
		m_sets[slot]->retired.push_back(std::move(it->second));

	m_textures.erase(it);
}

D3D12_GPU_DESCRIPTOR_HANDLE OverlayRenderer::BindTexture(Memory& memory, uint64_t textureId)
{
	ID3D12Resource* resource = m_whiteTexture.Get();
	uint64_t cacheKey = 0;

	if (textureId != 0)
	{
		const auto found = m_textures.find(textureId);
		if (found != m_textures.end() && found->second)
		{
			resource = found->second.Get();
			cacheKey = textureId;
		}
	}

	const auto cached = memory.boundSlot.find(cacheKey);
	UINT index = 0;

	if (cached != memory.boundSlot.end())
	{
		index = cached->second;
	}
	else
	{
		if (memory.nextDescriptor >= kMostTexturesPerFrame)
			return memory.srvHeap->GetGPUDescriptorHandleForHeapStart();

		index = memory.nextDescriptor++;
		memory.boundSlot[cacheKey] = index;

		D3D12_CPU_DESCRIPTOR_HANDLE cpu = memory.srvHeap->GetCPUDescriptorHandleForHeapStart();
		cpu.ptr += static_cast<SIZE_T>(index) * m_srvStep;

		D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
		view.Format = resource->GetDesc().Format;
		view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		view.Texture2D.MipLevels = 1;
		m_device->CreateShaderResourceView(resource, &view, cpu);
	}

	D3D12_GPU_DESCRIPTOR_HANDLE gpu = memory.srvHeap->GetGPUDescriptorHandleForHeapStart();
	gpu.ptr += static_cast<UINT64>(index) * m_srvStep;
	return gpu;
}

bool OverlayRenderer::Record(ID3D12GraphicsCommandList* list, ID3D12Resource* target, int slot,
	const OverlaySnapshot& snapshot)
{
	if (m_device == nullptr || list == nullptr || target == nullptr || slot < 0 || slot >= kMemorySets ||
		!m_sets[slot] || snapshot.draws.empty() || snapshot.vertices.empty())
	{
		return false;
	}

	if (!EnsureWhiteTexture(list, slot))
		return false;

	Memory& memory = *m_sets[slot];
	const uint64_t vertexBytes = static_cast<uint64_t>(snapshot.vertices.size()) * sizeof(OverlayVertex);
	uint8_t* vertexMapped = nullptr;
	D3D12_GPU_VIRTUAL_ADDRESS vertexAddress = 0;

	if (!memory.upload.Reserve(vertexBytes, vertexMapped, vertexAddress))
		return false;

	std::memcpy(vertexMapped, snapshot.vertices.data(), static_cast<size_t>(vertexBytes));

	D3D12_INDEX_BUFFER_VIEW ibv = {};
	bool hasIndices = false;

	if (!snapshot.indices.empty())
	{
		const uint64_t indexBytes = static_cast<uint64_t>(snapshot.indices.size()) * sizeof(uint32_t);
		uint8_t* indexMapped = nullptr;
		D3D12_GPU_VIRTUAL_ADDRESS indexAddress = 0;

		if (!memory.upload.Reserve(indexBytes, indexMapped, indexAddress))
			return false;

		std::memcpy(indexMapped, snapshot.indices.data(), static_cast<size_t>(indexBytes));
		ibv.BufferLocation = indexAddress;
		ibv.SizeInBytes = static_cast<UINT>(indexBytes);
		ibv.Format = DXGI_FORMAT_R32_UINT;
		hasIndices = true;
	}

	const D3D12_RESOURCE_DESC targetDesc = target->GetDesc();
	const D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
	m_device->CreateRenderTargetView(target, nullptr, rtv);

	const D3D12_VIEWPORT viewport = {
		0.0f, 0.0f, static_cast<float>(targetDesc.Width), static_cast<float>(targetDesc.Height), 0.0f, 1.0f
	};
	const D3D12_RECT fullRect = { 0, 0, static_cast<LONG>(targetDesc.Width), static_cast<LONG>(targetDesc.Height) };

	D3D12_VERTEX_BUFFER_VIEW vbv = {};
	vbv.BufferLocation = vertexAddress;
	vbv.SizeInBytes = static_cast<UINT>(vertexBytes);
	vbv.StrideInBytes = sizeof(OverlayVertex);

	ID3D12DescriptorHeap* heaps[] = { memory.srvHeap.Get() };
	list->SetGraphicsRootSignature(m_rootSignature.Get());
	list->SetDescriptorHeaps(1, heaps);
	list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
	list->RSSetViewports(1, &viewport);
	list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	list->IASetVertexBuffers(0, 1, &vbv);

	if (hasIndices)
		list->IASetIndexBuffer(&ibv);

	OverlayBlend activeBlend = OverlayBlend::Count;
	D3D12_RECT activeScissor = { -1, -1, -1, -1 };
	float activeTransform[16] = {};
	bool hasTransform = false;
	uint64_t activeTexture = UINT64_MAX;

	for (const OverlayDraw& draw : snapshot.draws)
	{
		if (draw.count == 0)
			continue;

		if (draw.blend != activeBlend)
		{
			const size_t blendIndex = static_cast<size_t>(draw.blend);
			if (blendIndex >= static_cast<size_t>(OverlayBlend::Count))
				continue;

			list->SetPipelineState(m_pipelines[blendIndex].Get());
			activeBlend = draw.blend;
		}

		const D3D12_RECT scissor = draw.hasScissor ? draw.scissor : fullRect;
		if (scissor.right <= scissor.left || scissor.bottom <= scissor.top)
			continue;

		if (!SameRect(scissor, activeScissor))
		{
			list->RSSetScissorRects(1, &scissor);
			activeScissor = scissor;
		}

		if (!hasTransform || std::memcmp(activeTransform, draw.transform, sizeof(activeTransform)) != 0)
		{
			list->SetGraphicsRoot32BitConstants(0, kConstantCount, draw.transform, 0);
			std::memcpy(activeTransform, draw.transform, sizeof(activeTransform));
			hasTransform = true;
		}

		if (draw.textureId != activeTexture)
		{
			list->SetGraphicsRootDescriptorTable(1, BindTexture(memory, draw.textureId));
			activeTexture = draw.textureId;
		}

		if (draw.indexed)
		{
			if (hasIndices)
				list->DrawIndexedInstanced(draw.count, 1, draw.firstIndex, draw.baseVertex, 0);
		}
		else
		{
			list->DrawInstanced(draw.count, 1, static_cast<UINT>(draw.baseVertex), 0);
		}
	}

	return true;
}

}
