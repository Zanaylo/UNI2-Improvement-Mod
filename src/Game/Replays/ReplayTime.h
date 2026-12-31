#pragma once

#include <cstdint>

#include <Windows.h>

namespace ReplayTime
{
	inline uint64_t Key(const SYSTEMTIME& time)
	{
		return (static_cast<uint64_t>(time.wYear) << 48) | (static_cast<uint64_t>(time.wMonth) << 40) |
			(static_cast<uint64_t>(time.wDay) << 32) | (static_cast<uint64_t>(time.wHour) << 24) |
			(static_cast<uint64_t>(time.wMinute) << 16) | (static_cast<uint64_t>(time.wSecond) << 8);
	}
}
