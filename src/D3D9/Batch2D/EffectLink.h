#pragma once

#include "D3D9/Batch2D/EffectSource.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace Batch2D
{
	constexpr const char* kLinkVertexEntry = "LinkVertex";
	constexpr const char* kLinkPixelEntry = "LinkPixel";
	constexpr uint32_t kLinkRegister = 1;
	constexpr uint32_t kLinkConstantCount = 12;
	constexpr uint32_t kLinkAlphaTest = 1;
	constexpr uint32_t kLinkScaledScreen = 2;

	const char* BuildLink(std::string_view code, const PassEntries& pass, bool pretransformed, std::string& hlsl);
}
