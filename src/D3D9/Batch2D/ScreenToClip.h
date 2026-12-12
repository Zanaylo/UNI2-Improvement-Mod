#pragma once

#include <d3d12.h>

namespace Batch2D
{
	struct ScreenScale
	{
		float x = 1.0f;
		float y = 1.0f;
	};

	struct ScreenToClip
	{
		float offset[4];
		float scale[4];
		float halfPixel[2];
		bool scaled;
	};

	constexpr const char* kScreenToClipHlsl = R"(
float4 LinkScreenToClip(float4 position, float4 offset, float4 scale, float2 halfPixel, bool scaled)
{
	float w = rcp(position.w);
	if (scaled)
	{
		float2 xy = (position.xy * scale.xy + offset.xy) * w;
		return float4(mad(halfPixel, w, xy), position.z * w, w);
	}

	float4 clip = (position + offset) * scale * w;
	return float4(clip.xyz, w);
}
)";

	ScreenToClip ScreenToClipFor(const D3D12_VIEWPORT& viewport, ScreenScale scale = {});
}
