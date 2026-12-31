#pragma once

#include <cstdint>

namespace InputLatency
{
	constexpr float kMostMs = 100.0f;

	void Install();
	void Shutdown();

	float Milliseconds();
	void SetMilliseconds(float milliseconds);
	void Save();

	void ApplyKeyboard(uint8_t* keyState);
	void ApplyPad(void* device, void* state, unsigned long size);
}
