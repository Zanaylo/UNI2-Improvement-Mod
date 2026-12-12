#pragma once

#include <cstddef>
#include <cstdint>

namespace EffectMatrices
{
	constexpr int kFloats = 16;

	bool Install(char* status, size_t capacity);
	void SetEnabled(bool enabled);
	void Forget();

	const float* World();
	const float* View();
	const float* Projection();

}
