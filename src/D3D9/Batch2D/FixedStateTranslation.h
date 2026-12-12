#pragma once

#include <d3d12.h>

#include <cstdint>

namespace Batch2D
{
	constexpr uint8_t kFirstGameBlend = 1;
	constexpr uint8_t kLastGameBlend = 8;

	struct GameBlend
	{
		uint32_t operation;
		uint32_t enabled;
		uint32_t source;
		uint32_t destination;
		uint32_t separateAlpha;
		uint32_t sourceAlpha;
		uint32_t destinationAlpha;
	};

	D3D12_RENDER_TARGET_BLEND_DESC ToTargetBlend(const GameBlend& blend);
	D3D12_FILTER ToFilter(uint32_t magnification);
}
