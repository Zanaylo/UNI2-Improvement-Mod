#pragma once

#include "D3D9/Batch2D/FixedStateTranslation.h"
#include "D3D9/Batch2D/ReplayRule.h"

#include <d3d9.h>

#include <cstdint>

namespace SpriteBatcher
{
	struct BatchState
	{
		uint32_t primitive;
		uint32_t fvf;
		uint32_t stride;
		IDirect3DBaseTexture9* texture;
		uint8_t blend;
		uint8_t filter;
		uint16_t binding;
		uint16_t unknown14;
		uint16_t unknown16;
		uint32_t unknown18;
		IDirect3DSurface9* target;
	};
	static_assert(sizeof(BatchState) == 0x20, "the batch record is 0x20 bytes");

	bool ReadCurrent(BatchState& state, uint32_t& primitives);
	bool ReadStreamStride(const void* stream, uint32_t& stride);
	const void* CurrentStream();
	bool ReadStreamCounts(const void* stream, Batch2D::StreamCounts& counts);
	IDirect3DDevice9* Device();
	bool ReadEffect(uint16_t binding, const void*& effect, const void*& technique);
	bool ReadBlend(uint8_t index, Batch2D::GameBlend& blend);
	uint32_t ReadMagnification(uint8_t index);
}
