#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace Device11
{
	constexpr uint32_t kConstantSlots = 4;
	constexpr uint32_t kTextureSlots = 32;
	constexpr uint32_t kSamplerSlots = 16;

	struct ShaderUsage
	{
		std::array<uint32_t, kConstantSlots> constantBytes;
		uint32_t textures;
		uint32_t samplers;
	};

	bool ReadShaderUsage(const void* code, size_t size, ShaderUsage& usage);
}
