#pragma once

#include <cstddef>
#include <cstdint>

namespace GgpoInputPacket
{
	bool IsWellFormed(const uint8_t* packet, size_t size);
}
