#include "D3D9/Stage3D/StageRules.h"

namespace Stage3D {

namespace {

constexpr uint32_t kStageFvf = 0x152;
constexpr uint32_t kSingleSample = 1;

}

bool IsStageDraw(uint32_t fvf, uint32_t multisample)
{
	return fvf == kStageFvf && multisample > kSingleSample;
}

DXGI_FORMAT DepthViewFormat(DXGI_FORMAT resource)
{
	switch (resource)
	{
	case DXGI_FORMAT_R16_TYPELESS:
	case DXGI_FORMAT_D16_UNORM:
		return DXGI_FORMAT_D16_UNORM;
	case DXGI_FORMAT_R24G8_TYPELESS:
	case DXGI_FORMAT_D24_UNORM_S8_UINT:
		return DXGI_FORMAT_D24_UNORM_S8_UINT;
	case DXGI_FORMAT_R32_TYPELESS:
	case DXGI_FORMAT_D32_FLOAT:
		return DXGI_FORMAT_D32_FLOAT;
	default:
		return DXGI_FORMAT_UNKNOWN;
	}
}

}
