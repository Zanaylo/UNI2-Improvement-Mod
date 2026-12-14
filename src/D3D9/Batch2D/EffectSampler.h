#pragma once

#include "D3D9/Batch2D/EffectSource.h"

#include <d3d12.h>

#include <cstdint>

namespace Batch2D
{
	D3D12_SAMPLER_DESC ToSampler(const SamplerSpec& spec, bool batchLinear);
	D3D12_CULL_MODE ToCullMode(uint32_t cullMode);
	uint32_t TextureTableWidth(uint32_t width, uint32_t textureSlot, uint32_t mostSlots);
}
