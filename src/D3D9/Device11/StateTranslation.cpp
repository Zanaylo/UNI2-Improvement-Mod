#include "D3D9/Device11/StateTranslation.h"

namespace Device11 {

namespace {

// Direct3D 11 refuses a state object with a zeroed enum even where the feature is off; Direct3D 12 takes it.
template <typename To, typename From>
To Or(From value, To fallback)
{
	return value != static_cast<From>(0) ? static_cast<To>(value) : fallback;
}

D3D11_RENDER_TARGET_BLEND_DESC ToTargetBlend(const D3D12_RENDER_TARGET_BLEND_DESC& target)
{
	D3D11_RENDER_TARGET_BLEND_DESC desc = {};
	desc.BlendEnable = target.BlendEnable;
	desc.SrcBlend = Or(target.SrcBlend, D3D11_BLEND_ONE);
	desc.DestBlend = Or(target.DestBlend, D3D11_BLEND_ZERO);
	desc.BlendOp = Or(target.BlendOp, D3D11_BLEND_OP_ADD);
	desc.SrcBlendAlpha = Or(target.SrcBlendAlpha, D3D11_BLEND_ONE);
	desc.DestBlendAlpha = Or(target.DestBlendAlpha, D3D11_BLEND_ZERO);
	desc.BlendOpAlpha = Or(target.BlendOpAlpha, D3D11_BLEND_OP_ADD);
	desc.RenderTargetWriteMask = target.RenderTargetWriteMask;
	return desc;
}

D3D11_DEPTH_STENCILOP_DESC ToStencilFace(const D3D12_DEPTH_STENCILOP_DESC& face)
{
	D3D11_DEPTH_STENCILOP_DESC desc = {};
	desc.StencilFailOp = Or(face.StencilFailOp, D3D11_STENCIL_OP_KEEP);
	desc.StencilDepthFailOp = Or(face.StencilDepthFailOp, D3D11_STENCIL_OP_KEEP);
	desc.StencilPassOp = Or(face.StencilPassOp, D3D11_STENCIL_OP_KEEP);
	desc.StencilFunc = Or(face.StencilFunc, D3D11_COMPARISON_ALWAYS);
	return desc;
}

template <typename Sampler>
D3D11_SAMPLER_DESC WithoutBorder(const Sampler& sampler)
{
	D3D11_SAMPLER_DESC desc = {};
	desc.Filter = static_cast<D3D11_FILTER>(sampler.Filter);
	desc.AddressU = Or(sampler.AddressU, D3D11_TEXTURE_ADDRESS_CLAMP);
	desc.AddressV = Or(sampler.AddressV, D3D11_TEXTURE_ADDRESS_CLAMP);
	desc.AddressW = Or(sampler.AddressW, D3D11_TEXTURE_ADDRESS_CLAMP);
	desc.MipLODBias = sampler.MipLODBias;
	desc.MaxAnisotropy = sampler.MaxAnisotropy > 0 ? sampler.MaxAnisotropy : 1;
	desc.ComparisonFunc = Or(sampler.ComparisonFunc, D3D11_COMPARISON_NEVER);
	desc.MinLOD = sampler.MinLOD;
	desc.MaxLOD = sampler.MaxLOD;
	return desc;
}

}

D3D11_BLEND_DESC ToBlendState(const D3D12_BLEND_DESC& blend)
{
	D3D11_BLEND_DESC desc = {};
	desc.AlphaToCoverageEnable = blend.AlphaToCoverageEnable;
	desc.IndependentBlendEnable = blend.IndependentBlendEnable;
	for (UINT target = 0; target < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++target)
		desc.RenderTarget[target] = ToTargetBlend(blend.RenderTarget[target]);

	return desc;
}

D3D11_RASTERIZER_DESC ToRasterizerState(const D3D12_RASTERIZER_DESC& rasterizer)
{
	D3D11_RASTERIZER_DESC desc = {};
	desc.FillMode = Or(rasterizer.FillMode, D3D11_FILL_SOLID);
	desc.CullMode = Or(rasterizer.CullMode, D3D11_CULL_NONE);
	desc.FrontCounterClockwise = rasterizer.FrontCounterClockwise;
	desc.DepthBias = rasterizer.DepthBias;
	desc.DepthBiasClamp = rasterizer.DepthBiasClamp;
	desc.SlopeScaledDepthBias = rasterizer.SlopeScaledDepthBias;
	desc.DepthClipEnable = rasterizer.DepthClipEnable;
	desc.ScissorEnable = TRUE;
	desc.MultisampleEnable = rasterizer.MultisampleEnable;
	desc.AntialiasedLineEnable = rasterizer.AntialiasedLineEnable;
	return desc;
}

D3D11_DEPTH_STENCIL_DESC ToDepthStencilState(const D3D12_DEPTH_STENCIL_DESC& depth)
{
	D3D11_DEPTH_STENCIL_DESC desc = {};
	desc.DepthEnable = depth.DepthEnable;
	desc.DepthWriteMask = static_cast<D3D11_DEPTH_WRITE_MASK>(depth.DepthWriteMask);
	desc.DepthFunc = Or(depth.DepthFunc, D3D11_COMPARISON_ALWAYS);
	desc.StencilEnable = depth.StencilEnable;
	desc.StencilReadMask = depth.StencilReadMask;
	desc.StencilWriteMask = depth.StencilWriteMask;
	desc.FrontFace = ToStencilFace(depth.FrontFace);
	desc.BackFace = ToStencilFace(depth.BackFace);
	return desc;
}

D3D11_SAMPLER_DESC ToSamplerState(const D3D12_SAMPLER_DESC& sampler)
{
	D3D11_SAMPLER_DESC desc = WithoutBorder(sampler);
	for (int channel = 0; channel < 4; ++channel)
		desc.BorderColor[channel] = sampler.BorderColor[channel];

	return desc;
}

D3D11_SAMPLER_DESC ToSamplerState(const D3D12_STATIC_SAMPLER_DESC& sampler)
{
	D3D11_SAMPLER_DESC desc = WithoutBorder(sampler);
	const float shade = sampler.BorderColor == D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE ? 1.0f : 0.0f;
	const float alpha = sampler.BorderColor == D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK ? 0.0f : 1.0f;
	desc.BorderColor[0] = shade;
	desc.BorderColor[1] = shade;
	desc.BorderColor[2] = shade;
	desc.BorderColor[3] = alpha;
	return desc;
}

UINT TextureBindFlags(const D3D12_RESOURCE_DESC& desc)
{
	if ((desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) != 0)
		return D3D11_BIND_DEPTH_STENCIL;

	const bool target = (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) != 0 || desc.SampleDesc.Count > 1;
	return target ? D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET : D3D11_BIND_SHADER_RESOURCE;
}

}
