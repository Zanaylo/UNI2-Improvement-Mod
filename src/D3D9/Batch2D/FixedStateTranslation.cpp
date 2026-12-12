#include "D3D9/Batch2D/FixedStateTranslation.h"

namespace Batch2D {

namespace {

constexpr uint32_t kD3d9Linear = 2;
constexpr uint32_t kD3d9Anisotropic = 3;
constexpr uint32_t kD3d9BothSourceAlpha = 12;
constexpr uint32_t kD3d9BothInverseSourceAlpha = 13;

D3D12_BLEND ToBlend(uint32_t factor)
{
	if (factor == kD3d9BothSourceAlpha)
		return D3D12_BLEND_SRC_ALPHA;

	if (factor == kD3d9BothInverseSourceAlpha)
		return D3D12_BLEND_INV_SRC_ALPHA;

	return static_cast<D3D12_BLEND>(factor);
}

D3D12_BLEND ToAlphaBlend(uint32_t factor)
{
	switch (ToBlend(factor))
	{
	case D3D12_BLEND_SRC_COLOR:
		return D3D12_BLEND_SRC_ALPHA;
	case D3D12_BLEND_INV_SRC_COLOR:
		return D3D12_BLEND_INV_SRC_ALPHA;
	case D3D12_BLEND_DEST_COLOR:
		return D3D12_BLEND_DEST_ALPHA;
	case D3D12_BLEND_INV_DEST_COLOR:
		return D3D12_BLEND_INV_DEST_ALPHA;
	default:
		return ToBlend(factor);
	}
}

}

D3D12_RENDER_TARGET_BLEND_DESC ToTargetBlend(const GameBlend& blend)
{
	D3D12_RENDER_TARGET_BLEND_DESC desc = {};
	desc.BlendEnable = blend.enabled != 0 ? TRUE : FALSE;
	desc.SrcBlend = ToBlend(blend.source);
	desc.DestBlend = ToBlend(blend.destination);
	desc.BlendOp = static_cast<D3D12_BLEND_OP>(blend.operation);
	desc.SrcBlendAlpha = ToAlphaBlend(blend.separateAlpha != 0 ? blend.sourceAlpha : blend.source);
	desc.DestBlendAlpha = ToAlphaBlend(blend.separateAlpha != 0 ? blend.destinationAlpha : blend.destination);
	desc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	desc.LogicOp = D3D12_LOGIC_OP_NOOP;
	desc.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	return desc;
}

D3D12_FILTER ToFilter(uint32_t magnification)
{
	if (magnification == kD3d9Linear)
		return D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;

	return magnification == kD3d9Anisotropic ? D3D12_FILTER_ANISOTROPIC : D3D12_FILTER_MIN_MAG_MIP_POINT;
}

}
