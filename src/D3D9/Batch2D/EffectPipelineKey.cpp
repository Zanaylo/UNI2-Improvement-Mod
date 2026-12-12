#include "D3D9/Batch2D/EffectPipelineKey.h"

#include <cstring>

namespace Batch2D {

namespace {

class KeyWriter
{
public:
	explicit KeyWriter(EffectPipelineKey& key) : m_key(key) {}

	void Add(uint32_t value)
	{
		if (m_next < EffectPipelineKey::kValues)
			m_key.values[m_next++] = value;
	}

	void Add(const D3D12_DEPTH_STENCILOP_DESC& face)
	{
		Add(face.StencilFailOp);
		Add(face.StencilDepthFailOp);
		Add(face.StencilPassOp);
		Add(face.StencilFunc);
	}

private:
	EffectPipelineKey& m_key;
	int m_next = 0;
};

void AddBlend(KeyWriter& key, const D3D12_RENDER_TARGET_BLEND_DESC& blend)
{
	key.Add(blend.BlendEnable);
	key.Add(blend.LogicOpEnable);
	key.Add(blend.SrcBlend);
	key.Add(blend.DestBlend);
	key.Add(blend.BlendOp);
	key.Add(blend.SrcBlendAlpha);
	key.Add(blend.DestBlendAlpha);
	key.Add(blend.BlendOpAlpha);
	key.Add(blend.LogicOp);
	key.Add(blend.RenderTargetWriteMask);
}

void AddDepth(KeyWriter& key, const EffectDraw& draw)
{
	const D3D12_DEPTH_STENCIL_DESC state = draw.depth != nullptr ? draw.depthState : D3D12_DEPTH_STENCIL_DESC{};
	key.Add(draw.depth != nullptr ? 1u : 0u);
	key.Add(state.DepthEnable);
	key.Add(state.DepthWriteMask);
	key.Add(state.DepthFunc);
	key.Add(state.StencilEnable);
	key.Add(state.StencilReadMask);
	key.Add(state.StencilWriteMask);
	key.Add(state.FrontFace);
	key.Add(state.BackFace);
	key.Add(draw.depth != nullptr ? draw.depthFormat : DXGI_FORMAT_UNKNOWN);
}

void AddLayout(KeyWriter& key, const VertexLayout& layout)
{
	key.Add(layout.stride);
	key.Add(layout.positionFormat);
	key.Add(layout.normalOffset);
	key.Add(layout.diffuseOffset);
	key.Add(layout.specularOffset);
	key.Add(layout.uvOffset);
	key.Add(layout.pretransformed ? 1u : 0u);
}

}

EffectPipelineKey EffectPipelineKeyOf(const EffectDraw& draw, const D3D12_RESOURCE_DESC& target)
{
	EffectPipelineKey key = {};
	key.program = draw.program;
	KeyWriter writer(key);
	AddBlend(writer, draw.blend);
	writer.Add(draw.cull);
	AddDepth(writer, draw);
	AddLayout(writer, draw.layout);
	const UINT targetCount = draw.targetCount > 0 && draw.targetCount <= EffectDraw::kMostTargets ? draw.targetCount : 1u;
	writer.Add(targetCount);
	writer.Add(target.Format);
	for (UINT i = 1; i < EffectDraw::kMostTargets; ++i)
	{
		ID3D12Resource* extra = i < targetCount ? draw.extraTargets[i - 1] : nullptr;
		writer.Add(extra != nullptr ? extra->GetDesc().Format : DXGI_FORMAT_UNKNOWN);
	}
	writer.Add(target.SampleDesc.Count);
	writer.Add(target.SampleDesc.Quality);
	return key;
}

bool SamePipeline(const EffectPipelineKey& a, const EffectPipelineKey& b)
{
	return a.program == b.program && memcmp(a.values, b.values, sizeof(a.values)) == 0;
}

}
