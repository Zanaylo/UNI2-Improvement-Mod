#pragma once

namespace FrameList
{
	struct ScreenPoint
	{
		float x;
		float y;
	};

	struct ScreenRect
	{
		float left;
		float top;
		float right;
		float bottom;
	};

	ScreenRect RectOf(const ScreenPoint* points, int count);

	bool ProjectThrough(const float* const* matrices, int count, const float (&point)[3], float width, float height,
		ScreenPoint& out);

	bool ProjectToScreen(const float (&world)[16], const float (&view)[16], const float (&projection)[16],
		const float (&point)[3], float width, float height, ScreenPoint& out);
}
