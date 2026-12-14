#include "Addons/AddonPaths.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>

namespace {

constexpr char kSeparator = '\\';

bool IsAbsolute(const std::string& path)
{
	if (path.size() >= 2 && path[1] == ':')
		return true;

	return !path.empty() && path[0] == kSeparator;
}

std::string WithoutLeadingDot(const std::string& path)
{
	if (path.size() >= 2 && path[0] == '.' && path[1] == kSeparator)
		return path.substr(2);

	return path;
}

bool StartsWithNoCase(const std::string& text, const std::string& prefix)
{
	if (text.size() < prefix.size())
		return false;

	for (size_t i = 0; i < prefix.size(); ++i)
	{
		if (std::tolower(static_cast<unsigned char>(text[i])) != std::tolower(static_cast<unsigned char>(prefix[i])))
			return false;
	}

	return true;
}

std::string ForwardSlashes(std::string text)
{
	std::replace(text.begin(), text.end(), '\\', '/');
	return text;
}

}

std::string AddonPaths::Resolve(const std::string& folder, const std::string& path)
{
	std::string normalised = path;
	std::replace(normalised.begin(), normalised.end(), '/', kSeparator);

	if (IsAbsolute(normalised))
		return normalised;

	normalised = WithoutLeadingDot(normalised);

	if (normalised.empty())
		return folder;

	if (!folder.empty() && folder.back() == kSeparator)
		return folder + normalised;

	return folder + kSeparator + normalised;
}

bool AddonPaths::ResolveContained(const std::string& folder, const std::string& path, std::string& outResolved)
{
	outResolved.clear();

	if (folder.empty() || path.empty())
		return false;

	std::string normalised = path;
	std::replace(normalised.begin(), normalised.end(), '/', kSeparator);

	if (IsAbsolute(normalised) || normalised.find(':') != std::string::npos)
		return false;

	for (const char c : normalised)
	{
		const unsigned char u = static_cast<unsigned char>(c);

		if (u < 0x20 || u == 0x7f)
			return false;
	}

	size_t cursor = 0;

	while (cursor < normalised.size())
	{
		const size_t next = normalised.find(kSeparator, cursor);
		const size_t end = next == std::string::npos ? normalised.size() : next;
		const std::string seg = normalised.substr(cursor, end - cursor);

		if (seg == "..")
			return false;

		cursor = next == std::string::npos ? normalised.size() : next + 1;
	}

	char fullBase[MAX_PATH * 4] = {};
	char fullTarget[MAX_PATH * 4] = {};
	const std::string combined = Resolve(folder, normalised);
	const DWORD baseLen = GetFullPathNameA(folder.c_str(), sizeof(fullBase), fullBase, nullptr);
	const DWORD targetLen = GetFullPathNameA(combined.c_str(), sizeof(fullTarget), fullTarget, nullptr);

	if (baseLen == 0 || baseLen >= sizeof(fullBase) || targetLen == 0 || targetLen >= sizeof(fullTarget))
		return false;

	std::string base(fullBase, baseLen);
	std::string target(fullTarget, targetLen);

	while (base.size() > 3 && base.back() == kSeparator)
		base.pop_back();

	if (!StartsWithNoCase(target, base + kSeparator))
		return false;

	const DWORD attrs = GetFileAttributesA(target.c_str());

	if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
		return false;

	outResolved = std::move(target);
	return true;
}

std::string AddonPaths::RmlUrl(const std::string& root, const std::string& fullPath)
{
	std::string full = ForwardSlashes(fullPath);
	std::string base = ForwardSlashes(root);

	while (!base.empty() && base.back() == '/')
		base.pop_back();

	if (!base.empty() && StartsWithNoCase(full, base + "/"))
		return full.substr(base.size() + 1);

	// Rml::URL treats a colon before the first slash as a URL scheme and drops the path.
	if (full.size() >= 2 && full[1] == ':')
		full[1] = '|';

	return full;
}

std::string AddonPaths::FromRmlUrl(const std::string& root, const std::string& rmlPath)
{
	std::string path = rmlPath;
	std::replace(path.begin(), path.end(), '/', kSeparator);

	if (path.size() >= 2 && path[1] == '|')
	{
		path[1] = ':';
		return path;
	}

	return Resolve(root, path);
}
