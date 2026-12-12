#include "D3D9/Device/PipelineStream.h"

#include <cstddef>
#include <cstdint>

namespace PipelineStream
{

namespace {

size_t AlignUp(size_t value, size_t alignment)
{
	return (value + alignment - 1) / alignment * alignment;
}

class StreamReader
{
public:
	StreamReader(const uint8_t* base, size_t size, size_t at) : m_base(base), m_size(size), m_at(at) {}

	template <typename Inner>
	const Inner* Take(size_t& next) const
	{
		const size_t inner = AlignUp(m_at + sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE), alignof(Inner));
		next = AlignUp(inner + sizeof(Inner), sizeof(void*));
		return next <= m_size ? reinterpret_cast<const Inner*>(m_base + inner) : nullptr;
	}

private:
	const uint8_t* m_base;
	size_t m_size;
	size_t m_at;
};

template <typename Inner>
bool Skip(const StreamReader& reader, size_t& next)
{
	return reader.Take<Inner>(next) != nullptr;
}

template <typename Inner>
bool Copy(const StreamReader& reader, size_t& next, Inner& into)
{
	const Inner* value = reader.Take<Inner>(next);
	if (value == nullptr)
		return false;

	into = *value;
	return true;
}

bool ReadTargets(const StreamReader& reader, size_t& next, PipelineView& view)
{
	const D3D12_RT_FORMAT_ARRAY* targets = reader.Take<D3D12_RT_FORMAT_ARRAY>(next);
	if (targets == nullptr)
		return false;

	view.targetFormat = targets->NumRenderTargets > 0 ? targets->RTFormats[0] : DXGI_FORMAT_UNKNOWN;
	return true;
}

bool ReadSubobject(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type, const StreamReader& reader, size_t& next, PipelineView& view)
{
	switch (type)
	{
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: return Copy(reader, next, view.vertex);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS: return Copy(reader, next, view.pixel);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: return Copy(reader, next, view.layout);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: return Copy(reader, next, view.samples);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: return Copy(reader, next, view.depthFormat);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: return ReadTargets(reader, next, view);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: return Skip<ID3D12RootSignature*>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS:
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS:
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS:
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS:
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS: return Skip<D3D12_SHADER_BYTECODE>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: return Skip<D3D12_STREAM_OUTPUT_DESC>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: return Skip<D3D12_BLEND_DESC>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: return Skip<UINT>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: return Skip<D3D12_RASTERIZER_DESC>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: return Skip<D3D12_DEPTH_STENCIL_DESC>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE: return Skip<D3D12_INDEX_BUFFER_STRIP_CUT_VALUE>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: return Skip<D3D12_PRIMITIVE_TOPOLOGY_TYPE>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK: return Skip<UINT>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: return Skip<D3D12_CACHED_PIPELINE_STATE>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: return Skip<D3D12_PIPELINE_STATE_FLAGS>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: return Skip<D3D12_DEPTH_STENCIL_DESC1>(reader, next);
	case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING: return Skip<D3D12_VIEW_INSTANCING_DESC>(reader, next);
	default: return false;
	}
}

}

PipelineView FromGraphicsDesc(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc)
{
	PipelineView view;
	view.vertex = desc.VS;
	view.pixel = desc.PS;
	view.layout = desc.InputLayout;
	view.samples = desc.SampleDesc;
	view.depthFormat = desc.DSVFormat;
	view.targetFormat = desc.NumRenderTargets > 0 ? desc.RTVFormats[0] : DXGI_FORMAT_UNKNOWN;
	return view;
}

bool FromStream(const D3D12_PIPELINE_STATE_STREAM_DESC& desc, PipelineView& view)
{
	const uint8_t* base = static_cast<const uint8_t*>(desc.pPipelineStateSubobjectStream);
	size_t at = 0;
	while (at + sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE) <= desc.SizeInBytes)
	{
		const auto type = *reinterpret_cast<const D3D12_PIPELINE_STATE_SUBOBJECT_TYPE*>(base + at);
		size_t next = 0;
		if (!ReadSubobject(type, StreamReader(base, desc.SizeInBytes, at), next, view))
			return false;

		at = next;
	}

	return true;
}

}
