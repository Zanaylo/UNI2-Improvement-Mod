#include "Core/Log/LogRetention.h"

namespace {

constexpr ULONGLONG kTicksPerDay = 24ull * 60 * 60 * 10000000;

ULONGLONG TicksOf(const FILETIME& time)
{
	return static_cast<ULONGLONG>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
}

}

bool LogRetention::IsExpired(const FILETIME& lastWrite, const FILETIME& now)
{
	return TicksOf(now) > TicksOf(lastWrite) + kDaysKept * kTicksPerDay;
}

int LogRetention::DeleteExpired(const std::string& folder, const char* pattern, const FILETIME& now)
{
	WIN32_FIND_DATAA entry = {};
	const HANDLE search = FindFirstFileA((folder + "\\" + pattern).c_str(), &entry);

	if (search == INVALID_HANDLE_VALUE)
		return 0;

	int deleted = 0;

	do
	{
		const bool isFile = (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;

		if (isFile && IsExpired(entry.ftLastWriteTime, now) && DeleteFileA((folder + "\\" + entry.cFileName).c_str()))
			++deleted;
	} while (FindNextFileA(search, &entry));

	FindClose(search);
	return deleted;
}
