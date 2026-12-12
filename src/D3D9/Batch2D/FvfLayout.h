#pragma once

#include <dxgiformat.h>

#include <cstdint>

namespace Batch2D
{
	constexpr uint32_t kAbsent = 0xffffffffu;

	struct VertexLayout
	{
		uint32_t stride;
		DXGI_FORMAT positionFormat;
		uint32_t normalOffset;
		uint32_t diffuseOffset;
		uint32_t specularOffset;
		uint32_t uvOffset;
		bool pretransformed;
	};

	bool VertexLayoutOf(uint32_t fvf, VertexLayout& layout);
}
