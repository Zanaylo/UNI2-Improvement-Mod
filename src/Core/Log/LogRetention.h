#pragma once

#include <windows.h>

#include <string>

namespace LogRetention
{
	constexpr int kDaysKept = 3;

	bool IsExpired(const FILETIME& lastWrite, const FILETIME& now);
	int DeleteExpired(const std::string& folder, const char* pattern, const FILETIME& now);
}
