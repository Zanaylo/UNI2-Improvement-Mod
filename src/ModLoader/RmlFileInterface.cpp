#include "ModLoader/RmlFileInterface.h"

#include "Core/FileSystem.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace {

bool HasTraversal(const std::string& normalized)
{
	if (normalized.find(':') != std::string::npos)
		return true;

	size_t cursor = 0;

	while (cursor < normalized.size())
	{
		const size_t next = normalized.find('/', cursor);
		const size_t end = next == std::string::npos ? normalized.size() : next;
		const std::string seg = normalized.substr(cursor, end - cursor);

		if (seg == "..")
			return true;

		cursor = next == std::string::npos ? normalized.size() : next + 1;
	}

	return false;
}

bool IsAllowedIconCachePath(const std::string& path)
{
	if (path.size() < 8 || (path[0] == '\\' && path[1] == '\\'))
		return false;

	if (path.find("..") != std::string::npos)
		return false;

	std::string lower = path;
	for (char& c : lower)
		c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

	if (lower.find("\\cache\\addonicons\\") == std::string::npos)
		return false;

	auto endsWith = [&lower](const char* ext)
	{
		const size_t n = strlen(ext);
		return lower.size() >= n && lower.compare(lower.size() - n, n, ext) == 0;
	};

	return endsWith(".png") || endsWith(".jpg") || endsWith(".jpeg") || endsWith(".bmp");
}

std::string NormalizePath(const std::string& raw)
{
	std::string out = raw;

	for (char& c : out)
	{
		if (c == '\\')
			c = '/';
	}

	while (out.size() >= 2 && out[0] == '.' && out[1] == '/')
		out.erase(0, 2);

	while (!out.empty() && out[0] == '/')
		out.erase(0, 1);

	return out;
}

std::string ResourceKeyOf(const std::string& normalized)
{
	std::string key;

	for (char c : normalized)
	{
		if (c == '/' || c == '\\' || c == '-' || c == '.')
			key.push_back('_');
		else
			key.push_back(static_cast<char>(toupper(static_cast<unsigned char>(c))));
	}

	return key;
}

bool LoadEmbeddedAsset(const std::string& normalized, std::vector<uint8_t>& out)
{
	const HMODULE module = GetModuleHandleA(nullptr);

	if (module == nullptr)
		return false;

	const std::string key = ResourceKeyOf(normalized);
	const HRSRC found = FindResourceA(module, key.c_str(), "RMLASSET");

	if (found == nullptr)
		return false;

	const DWORD size = SizeofResource(module, found);
	const HGLOBAL loaded = LoadResource(module, found);

	if (size == 0 || loaded == nullptr)
		return false;

	const void* const data = LockResource(loaded);

	if (data == nullptr)
		return false;

	const auto* const bytes = static_cast<const uint8_t*>(data);
	out.assign(bytes, bytes + size);
	return true;
}

}

RmlFileInterface::RmlFileInterface(const std::string& diskRoot)
	: m_diskRoot(diskRoot)
{
}

RmlFileInterface::~RmlFileInterface() = default;

Rml::FileHandle RmlFileInterface::Open(const Rml::String& path)
{
	std::vector<uint8_t> data;

	if (path.size() > 4 && path.compare(0, 4, "abs:") == 0)
	{
		std::string absPath = path.substr(4);
		for (char& c : absPath)
		{
			if (c == '/')
				c = '\\';
		}

		if (!IsAllowedIconCachePath(absPath) || !ReadWholeFile(absPath, data) || data.empty())
			return 0;

		const uintptr_t handle = m_nextHandle++;
		m_open.emplace(handle, Entry{ std::move(data), 0 });
		return static_cast<Rml::FileHandle>(handle);
	}

	const std::string normalized = NormalizePath(path);

	if (normalized.empty() || HasTraversal(normalized))
		return 0;

	if (!m_diskRoot.empty())
	{
		std::string diskPath = m_diskRoot + "\\" + normalized;

		for (char& c : diskPath)
		{
			if (c == '/')
				c = '\\';
		}

		ReadWholeFile(diskPath, data);
	}

	if (data.empty() && !LoadEmbeddedAsset(normalized, data))
		return 0;

	const uintptr_t handle = m_nextHandle++;
	m_open.emplace(handle, Entry{ std::move(data), 0 });
	return static_cast<Rml::FileHandle>(handle);
}

void RmlFileInterface::Close(Rml::FileHandle file)
{
	m_open.erase(static_cast<uintptr_t>(file));
}

size_t RmlFileInterface::Read(void* buffer, size_t size, Rml::FileHandle file)
{
	const auto it = m_open.find(static_cast<uintptr_t>(file));

	if (it == m_open.end() || buffer == nullptr || size == 0)
		return 0;

	Entry& entry = it->second;

	if (entry.pos >= entry.data.size())
		return 0;

	const size_t avail = entry.data.size() - entry.pos;
	const size_t take = size < avail ? size : avail;
	memcpy(buffer, entry.data.data() + entry.pos, take);
	entry.pos += take;
	return take;
}

bool RmlFileInterface::Seek(Rml::FileHandle file, long offset, int origin)
{
	const auto it = m_open.find(static_cast<uintptr_t>(file));

	if (it == m_open.end())
		return false;

	Entry& entry = it->second;
	int64_t target = 0;

	if (origin == SEEK_SET)
		target = static_cast<int64_t>(offset);
	else if (origin == SEEK_CUR)
		target = static_cast<int64_t>(entry.pos) + static_cast<int64_t>(offset);
	else if (origin == SEEK_END)
		target = static_cast<int64_t>(entry.data.size()) + static_cast<int64_t>(offset);
	else
		return false;

	if (target < 0 || static_cast<uint64_t>(target) > entry.data.size())
		return false;

	entry.pos = static_cast<size_t>(target);
	return true;
}

size_t RmlFileInterface::Tell(Rml::FileHandle file)
{
	const auto it = m_open.find(static_cast<uintptr_t>(file));
	return it == m_open.end() ? 0 : it->second.pos;
}

size_t RmlFileInterface::Length(Rml::FileHandle file)
{
	const auto it = m_open.find(static_cast<uintptr_t>(file));
	return it == m_open.end() ? 0 : it->second.data.size();
}
