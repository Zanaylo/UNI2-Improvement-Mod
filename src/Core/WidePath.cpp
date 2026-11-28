#include "Core/WidePath.h"

#include <Windows.h>

#include <vector>

namespace {

bool Narrow(const wchar_t* wide, std::string& out)
{
	BOOL lossy = FALSE;
	const int size = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, wide, -1, nullptr, 0, nullptr, &lossy);

	if (size <= 0 || lossy)
		return false;

	std::vector<char> buffer(static_cast<size_t>(size));
	WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, wide, -1, buffer.data(), size, nullptr, &lossy);

	if (lossy)
		return false;

	out.assign(buffer.data());
	return true;
}

std::wstring ShortForm(const wchar_t* path)
{
	const DWORD size = GetShortPathNameW(path, nullptr, 0);

	if (size == 0)
		return std::wstring();

	std::vector<wchar_t> buffer(size);

	if (GetShortPathNameW(path, buffer.data(), size) == 0)
		return std::wstring();

	return buffer.data();
}

}

std::string WidePath::ToAnsi(const wchar_t* path)
{
	if (path == nullptr || path[0] == L'\0')
		return std::string();

	std::string out;

	if (Narrow(path, out))
		return out;

	const std::wstring shortForm = ShortForm(path);

	if (shortForm.empty() || !Narrow(shortForm.c_str(), out))
		return std::string();

	return out;
}
