#pragma once

#include <cstddef>
#include <cstdint>

namespace EffectPasses
{
	struct Pass
	{
		const void* effect;
		const void* technique;
		uint32_t passIndex;
	};

	bool Install(char* status, size_t capacity);
	void Watch(bool on);
	Pass Current();
}
