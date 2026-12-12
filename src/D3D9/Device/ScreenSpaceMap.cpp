#include "D3D9/Device/ScreenSpaceMap.h"

ScreenSpaceMap ScreenSpaceMapFor(float x, float y, float width, float height, float scaleX, float scaleY)
{
	return { { 2.0f * scaleX / width, -2.0f * scaleY / height, -1.0f - 2.0f * x / width, 1.0f + 2.0f * y / height } };
}
