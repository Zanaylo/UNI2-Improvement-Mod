#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace RmlConvert
{
	uint32_t Argb(uint8_t r, uint8_t g, uint8_t b, uint8_t a);

	void RgbaToBgra(const uint8_t* rgba, size_t pixelCount, uint8_t* bgra);
	void Premultiply(std::vector<uint8_t>& bgra);

	void Ortho(float width, float height, float out[16]);
	void World(float x, float y, const float* columnMajorTransform, float out[16]);

	float DensityRatio(int backBufferHeight);
}
