#pragma once

#include <d3d12.h>

#include <cstdint>

namespace Stage3D
{
	D3D12_DEPTH_STENCIL_DESC ToDepthState(uint32_t enable, uint32_t write, uint32_t function);
}
