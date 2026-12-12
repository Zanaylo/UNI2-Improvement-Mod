#pragma once

struct ScreenSpaceMap
{
	float values[4];
};

ScreenSpaceMap ScreenSpaceMapFor(float x, float y, float width, float height, float scaleX, float scaleY);
