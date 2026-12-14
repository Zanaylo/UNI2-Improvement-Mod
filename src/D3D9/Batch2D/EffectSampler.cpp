#include "D3D9/Batch2D/EffectSampler.h"

namespace Batch2D {

namespace {

constexpr uint32_t kCullNone = 1;
constexpr uint32_t kCullClockwise = 2;

bool IsLinear(SamplerFilter filter, bool batchLinear)
{
	return filter == SamplerFilter::Unset ? batchLinear : filter == SamplerFilter::Linear;
}

D3D12_FILTER FilterOf(bool minifiedLinearly, bool magnifiedLinearly)
{
	if (minifiedLinearly)
		return magnifiedLinearly ? D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D12_FILTER_MIN_LINEAR_MAG_MIP_POINT;

	return magnifiedLinearly ? D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_POINT;
}

D3D12_TEXTURE_ADDRESS_MODE AddressOf(SamplerAddress address)
{
	switch (address)
	{
	case SamplerAddress::Wrap:
		return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	case SamplerAddress::Mirror:
		return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
	case SamplerAddress::Border:
		return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	default:
		return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	}
}

}

D3D12_SAMPLER_DESC ToSampler(const SamplerSpec& spec, bool batchLinear)
{
	D3D12_SAMPLER_DESC sampler = {};
	sampler.Filter = FilterOf(IsLinear(spec.minification, batchLinear), IsLinear(spec.magnification, batchLinear));
	sampler.AddressU = AddressOf(spec.addressU);
	sampler.AddressV = AddressOf(spec.addressV);
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	return sampler;
}

D3D12_CULL_MODE ToCullMode(uint32_t cullMode)
{
	if (cullMode == kCullNone)
		return D3D12_CULL_MODE_NONE;

	return cullMode == kCullClockwise ? D3D12_CULL_MODE_FRONT : D3D12_CULL_MODE_BACK;
}

uint32_t TextureTableWidth(uint32_t width, uint32_t textureSlot, uint32_t mostSlots)
{
	if (textureSlot >= mostSlots || textureSlot < width)
		return width;

	return textureSlot + 1;
}

}
