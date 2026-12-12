#include "D3D9/Batch2D/ScreenToClip.h"

#include "D3D9/Device/ScreenSpaceMap.h"

namespace Batch2D
{

namespace {

bool IsUnit(ScreenScale scale)
{
	return scale.x == 1.0f && scale.y == 1.0f;
}

ScreenToClip ScaledLikeTheScreenSpaceShader(const D3D12_VIEWPORT& viewport, ScreenScale scale, ScreenToClip transform)
{
	const ScreenSpaceMap map = ScreenSpaceMapFor(viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height,
		scale.x, scale.y);
	transform.scaled = true;
	transform.scale[0] = map.values[0];
	transform.scale[1] = map.values[1];
	transform.offset[0] = map.values[2];
	transform.offset[1] = map.values[3];
	return transform;
}

}

ScreenToClip ScreenToClipFor(const D3D12_VIEWPORT& viewport, ScreenScale scale)
{
	const float width = viewport.Width > 0.0f ? viewport.Width : 1.0f;
	const float height = viewport.Height > 0.0f ? viewport.Height : 1.0f;
	const float depthSpan = viewport.MaxDepth - viewport.MinDepth;
	const float invDepth = depthSpan != 0.0f ? 1.0f / depthSpan : 1.0f;

	D3D12_VIEWPORT safeViewport = viewport;
	safeViewport.Width = width;
	safeViewport.Height = height;

	ScreenToClip transform = {};
	transform.halfPixel[0] = 1.0f / width;
	transform.halfPixel[1] = -1.0f / height;
	if (!IsUnit(scale))
		return ScaledLikeTheScreenSpaceShader(safeViewport, scale, transform);

	transform.offset[0] = 0.5f - (width / 2.0f + viewport.TopLeftX);
	transform.offset[1] = 0.5f - (height / 2.0f + viewport.TopLeftY);
	transform.offset[2] = -viewport.MinDepth;
	transform.scale[0] = 2.0f / width;
	transform.scale[1] = -2.0f / height;
	transform.scale[2] = invDepth;
	transform.scale[3] = 1.0f;
	return transform;
}

}
