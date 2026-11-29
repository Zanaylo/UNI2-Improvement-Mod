#include "Overlay/Rml/RmlConvert.h"

#include <cstring>

namespace {

constexpr size_t kChannels = 4;
constexpr float kPixelCentre = 0.5f;
constexpr float kReferenceHeight = 1080.0f;

void Identity(float out[16])
{
	std::memset(out, 0, sizeof(float) * 16);
	out[0] = 1.0f;
	out[5] = 1.0f;
	out[10] = 1.0f;
	out[15] = 1.0f;
}

void Multiply(const float left[16], const float right[16], float out[16])
{
	for (int row = 0; row < 4; ++row)
	{
		for (int column = 0; column < 4; ++column)
		{
			float sum = 0.0f;

			for (int k = 0; k < 4; ++k)
				sum += left[row * 4 + k] * right[k * 4 + column];

			out[row * 4 + column] = sum;
		}
	}
}

uint8_t Scale(uint8_t channel, uint8_t alpha)
{
	return static_cast<uint8_t>((static_cast<unsigned>(channel) * alpha + 127u) / 255u);
}

}

uint32_t RmlConvert::Argb(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
	return (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(r) << 16) |
		(static_cast<uint32_t>(g) << 8) | b;
}

void RmlConvert::RgbaToBgra(const uint8_t* rgba, size_t pixelCount, uint8_t* bgra)
{
	for (size_t i = 0; i < pixelCount * kChannels; i += kChannels)
	{
		bgra[i] = rgba[i + 2];
		bgra[i + 1] = rgba[i + 1];
		bgra[i + 2] = rgba[i];
		bgra[i + 3] = rgba[i + 3];
	}
}

void RmlConvert::Premultiply(std::vector<uint8_t>& bgra)
{
	for (size_t i = 0; i + 3 < bgra.size(); i += kChannels)
	{
		const uint8_t alpha = bgra[i + 3];
		bgra[i] = Scale(bgra[i], alpha);
		bgra[i + 1] = Scale(bgra[i + 1], alpha);
		bgra[i + 2] = Scale(bgra[i + 2], alpha);
	}
}

void RmlConvert::Ortho(float width, float height, float out[16])
{
	const float left = kPixelCentre;
	const float right = width + kPixelCentre;
	const float top = kPixelCentre;
	const float bottom = height + kPixelCentre;

	std::memset(out, 0, sizeof(float) * 16);
	out[0] = 2.0f / (right - left);
	out[5] = 2.0f / (top - bottom);
	out[10] = 0.5f;
	out[12] = (left + right) / (left - right);
	out[13] = (top + bottom) / (bottom - top);
	out[14] = 0.5f;
	out[15] = 1.0f;
}

float RmlConvert::DensityRatio(int backBufferHeight)
{
	if (backBufferHeight <= 0)
		return 1.0f;

	return static_cast<float>(backBufferHeight) / kReferenceHeight;
}

void RmlConvert::World(float x, float y, const float* columnMajorTransform, float out[16])
{
	float translation[16];
	Identity(translation);
	translation[12] = x;
	translation[13] = y;

	if (columnMajorTransform == nullptr)
	{
		std::memcpy(out, translation, sizeof(translation));
		return;
	}

	Multiply(translation, columnMajorTransform, out);
}
