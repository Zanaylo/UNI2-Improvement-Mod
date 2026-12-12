#pragma once

#include "D3D9/Draw/DrawKinds.h"

#include <cstdint>

namespace Batch2D
{
	struct BatchKey
	{
		uint32_t target;
		uint32_t fvf;
		uint32_t primitive;
		uint32_t textureFormat;
		uint16_t technique;
		uint8_t blend;
		uint8_t filter;
	};

	using KindTally = DrawKinds::Tally<BatchKey>;
	using BatchKinds = DrawKinds::Kinds<BatchKey>;
}
