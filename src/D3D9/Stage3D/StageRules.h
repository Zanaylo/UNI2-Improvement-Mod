#pragma once

#include <dxgiformat.h>

#include <cstdint>

namespace Stage3D
{
	bool IsStageDraw(uint32_t fvf, uint32_t multisample);
	DXGI_FORMAT DepthViewFormat(DXGI_FORMAT resource);
}
