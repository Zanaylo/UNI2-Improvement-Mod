#include "D3D9/Overlay12/OverlayTypes.h"

#include <cstring>

namespace Overlay12 {

void MakeOrtho(float left, float right, float top, float bottom, float out[16])
{
	std::memset(out, 0, sizeof(float) * 16);

	if (right == left || bottom == top)
		return;

	out[0] = 2.0f / (right - left);
	out[5] = 2.0f / (top - bottom);
	out[10] = 0.5f;
	out[12] = (left + right) / (left - right);
	out[13] = (top + bottom) / (bottom - top);
	out[14] = 0.5f;
	out[15] = 1.0f;
}

void MultiplyMatrix(const float left[16], const float right[16], float out[16])
{
	float result[16] = {};

	for (int row = 0; row < 4; ++row)
	{
		for (int col = 0; col < 4; ++col)
		{
			float sum = 0.0f;
			for (int k = 0; k < 4; ++k)
				sum += left[row * 4 + k] * right[k * 4 + col];

			result[row * 4 + col] = sum;
		}
	}

	std::memcpy(out, result, sizeof(result));
}

D3D12_RECT ClampScissor(float left, float top, float right, float bottom, uint32_t width, uint32_t height)
{
	const float maxW = static_cast<float>(width);
	const float maxH = static_cast<float>(height);

	if (left < 0.0f) left = 0.0f;
	if (top < 0.0f) top = 0.0f;
	if (right > maxW) right = maxW;
	if (bottom > maxH) bottom = maxH;
	if (right < left) right = left;
	if (bottom < top) bottom = top;

	return {
		static_cast<LONG>(left),
		static_cast<LONG>(top),
		static_cast<LONG>(right),
		static_cast<LONG>(bottom)
	};
}

}
