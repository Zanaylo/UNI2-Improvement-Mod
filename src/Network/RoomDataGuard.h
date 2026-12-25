#pragma once

#include <cstddef>

namespace RoomDataGuard
{
	size_t SafeHexChars(const char* hex);

	bool Install();
	void OnFrame();
	long Trimmed();
}
