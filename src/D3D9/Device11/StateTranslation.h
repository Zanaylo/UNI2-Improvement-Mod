#pragma once

#include <d3d11_4.h>
#include <d3d12.h>

namespace Device11
{
	D3D11_BLEND_DESC ToBlendState(const D3D12_BLEND_DESC& blend);
	D3D11_RASTERIZER_DESC ToRasterizerState(const D3D12_RASTERIZER_DESC& rasterizer);
	D3D11_DEPTH_STENCIL_DESC ToDepthStencilState(const D3D12_DEPTH_STENCIL_DESC& depth);
	D3D11_SAMPLER_DESC ToSamplerState(const D3D12_SAMPLER_DESC& sampler);
	D3D11_SAMPLER_DESC ToSamplerState(const D3D12_STATIC_SAMPLER_DESC& sampler);
	UINT TextureBindFlags(const D3D12_RESOURCE_DESC& desc);
}
