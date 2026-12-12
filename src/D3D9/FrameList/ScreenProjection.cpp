#include "D3D9/FrameList/ScreenProjection.h"

namespace {

constexpr int kSize = 4;

void Transform(const float (&vector)[kSize], const float* matrix, float (&out)[kSize])
{
	for (int column = 0; column < kSize; ++column)
	{
		out[column] = 0.0f;
		for (int row = 0; row < kSize; ++row)
			out[column] += vector[row] * matrix[row * kSize + column];
	}
}

}

bool FrameList::ProjectThrough(const float* const* matrices, int count, const float (&point)[3], float width,
	float height, ScreenPoint& out)
{
	if (matrices == nullptr || count <= 0)
		return false;

	float vector[kSize] = { point[0], point[1], point[2], 1.0f };

	for (int i = 0; i < count; ++i)
	{
		float next[kSize] = {};
		Transform(vector, matrices[i], next);
		for (int axis = 0; axis < kSize; ++axis)
			vector[axis] = next[axis];
	}

	if (vector[3] <= 0.0f)
		return false;

	out.x = (vector[0] / vector[3] + 1.0f) * 0.5f * width;
	out.y = (1.0f - vector[1] / vector[3]) * 0.5f * height;
	return true;
}

bool FrameList::ProjectToScreen(const float (&world)[16], const float (&view)[16], const float (&projection)[16],
	const float (&point)[3], float width, float height, ScreenPoint& out)
{
	const float* const chain[] = { world, view, projection };
	return ProjectThrough(chain, 3, point, width, height, out);
}

FrameList::ScreenRect FrameList::RectOf(const ScreenPoint* points, int count)
{
	if (points == nullptr || count <= 0)
		return {};

	ScreenRect rect = { points[0].x, points[0].y, points[0].x, points[0].y };

	for (int i = 1; i < count; ++i)
	{
		rect.left = points[i].x < rect.left ? points[i].x : rect.left;
		rect.right = points[i].x > rect.right ? points[i].x : rect.right;
		rect.top = points[i].y < rect.top ? points[i].y : rect.top;
		rect.bottom = points[i].y > rect.bottom ? points[i].y : rect.bottom;
	}

	return rect;
}
