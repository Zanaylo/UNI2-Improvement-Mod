#include "Core/Formats/ZipArchive.h"

#include "Core/Formats/Deflate.h"
#include "Core/logger.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>

namespace {

constexpr uint32_t kLocalSignature = 0x04034b50;
constexpr uint32_t kCentralSignature = 0x02014b50;
constexpr uint32_t kEndSignature = 0x06054b50;

constexpr uint16_t kStored = 0;
constexpr uint16_t kDeflated = 8;
constexpr size_t kMaxDirectoryBytes = 32 * 1024 * 1024;
constexpr uint32_t kMaxEntries = 16384;
constexpr size_t kMaxEntryBytes = 64 * 1024 * 1024;
constexpr uint64_t kMaxTotalExtractBytes = 256ull * 1024 * 1024;

uint32_t Crc32(const uint8_t* data, size_t size)
{
	return Deflate::Crc32(data, size);
}

void Put16(std::vector<uint8_t>& out, uint16_t value)
{
	out.push_back(static_cast<uint8_t>(value & 0xff));
	out.push_back(static_cast<uint8_t>(value >> 8));
}

void Put32(std::vector<uint8_t>& out, uint32_t value)
{
	for (int i = 0; i < 4; ++i)
		out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xff));
}

uint16_t Read16(const uint8_t* at)
{
	return static_cast<uint16_t>(at[0] | (at[1] << 8));
}

uint32_t Read32(const uint8_t* at)
{
	return static_cast<uint32_t>(at[0]) | (static_cast<uint32_t>(at[1]) << 8) |
		(static_cast<uint32_t>(at[2]) << 16) | (static_cast<uint32_t>(at[3]) << 24);
}

bool ReadWhole(const std::string& path, std::vector<uint8_t>& out)
{
	FILE* handle = nullptr;

	if (fopen_s(&handle, path.c_str(), "rb") != 0 || handle == nullptr)
		return false;

	fseek(handle, 0, SEEK_END);
	const long size = ftell(handle);
	fseek(handle, 0, SEEK_SET);

	if (size <= 0)
	{
		fclose(handle);
		return false;
	}

	out.resize(static_cast<size_t>(size));
	const size_t read = fread(out.data(), 1, out.size(), handle);
	fclose(handle);

	return read == out.size();
}

bool IsReservedDeviceName(const std::string& segment)
{
	const size_t dot = segment.find('.');
	std::string stem = dot == std::string::npos ? segment : segment.substr(0, dot);

	while (!stem.empty() && stem.back() == ' ')
		stem.pop_back();

	static const char* const kReserved[] = {
		"CON", "PRN", "AUX", "NUL",
		"COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
		"LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
	};

	for (const char* reserved : kReserved)
	{
		if (_stricmp(stem.c_str(), reserved) == 0)
			return true;
	}

	return false;
}

bool SafeName(const std::string& name)
{
	if (name.empty() || name[0] == '/' || name[0] == '\\')
		return false;

	for (char c : name)
	{
		const unsigned char u = static_cast<unsigned char>(c);

		if (u < 0x20 || u == 0x7f || c == ':' || c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*')
			return false;
	}

	size_t cursor = 0;

	while (cursor < name.size())
	{
		size_t end = name.find_first_of("/\\", cursor);
		if (end == std::string::npos)
			end = name.size();

		const std::string seg = name.substr(cursor, end - cursor);
		cursor = end + 1;

		if (seg.empty())
		{
			if (end < name.size())
				continue;
			break;
		}

		if (seg == "." || seg == "..")
			return false;

		if (seg.back() == '.' || seg.back() == ' ')
			return false;

		if (IsReservedDeviceName(seg))
			return false;
	}

	return true;
}

bool HasReparsePointAlong(const std::string& baseFolder, const std::string& fullTarget)
{
	std::string current = baseFolder;

	while (!current.empty() && (current.back() == '\\' || current.back() == '/'))
		current.pop_back();

	const DWORD baseAttrs = GetFileAttributesA(current.c_str());

	if (baseAttrs != INVALID_FILE_ATTRIBUTES && (baseAttrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
		return true;

	size_t at = current.size();

	while (at < fullTarget.size())
	{
		if (fullTarget[at] == '\\' || fullTarget[at] == '/')
		{
			++at;
			continue;
		}

		const size_t next = fullTarget.find_first_of("\\/", at);
		const size_t end = next == std::string::npos ? fullTarget.size() : next;
		const std::string prefix = fullTarget.substr(0, end);
		const DWORD attrs = GetFileAttributesA(prefix.c_str());

		if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
			return true;

		if (next == std::string::npos)
			break;

		at = next + 1;
	}

	return false;
}

void SetStatus(char* status, int statusSize, const char* text)
{
	if (status == nullptr || statusSize <= 0)
		return;

	strncpy_s(status, static_cast<size_t>(statusSize), text, _TRUNCATE);
}

}

bool ZipArchive::IsSafePath(const std::string& name)
{
	return SafeName(name);
}

bool ZipArchive::MakeFolders(const std::string& path)
{
	for (size_t at = 0; at < path.size(); ++at)
	{
		if (path[at] != '\\' && path[at] != '/')
			continue;

		const std::string folder = path.substr(0, at);

		if (folder.size() > 2)
			CreateDirectoryA(folder.c_str(), nullptr);
	}

	return true;
}

bool ZipArchive::Writer::Open(const std::string& path)
{
	FILE* handle = nullptr;

	if (fopen_s(&handle, path.c_str(), "wb") != 0 || handle == nullptr)
	{
		snprintf(m_status, sizeof(m_status), "could not write %s", path.c_str());
		return false;
	}

	m_file = handle;
	m_records.clear();
	m_count = 0;
	strncpy_s(m_status, "writing", _TRUNCATE);
	return true;
}

bool ZipArchive::Writer::Add(const std::string& name, const uint8_t* data, size_t size,
	bool compress)
{
	if (m_file == nullptr)
		return false;

	FILE* handle = static_cast<FILE*>(m_file);

	std::vector<uint8_t> packed;
	uint16_t method = kStored;

	if (compress && size > 0 && Deflate::Compress(data, size, packed) && packed.size() < size)
		method = kDeflated;
	else
		packed.assign(data, data + size);

	Record record = {};
	record.name = name;
	record.crc = Crc32(data, size);
	record.stored = static_cast<uint32_t>(packed.size());
	record.plain = static_cast<uint32_t>(size);
	record.offset = static_cast<uint32_t>(ftell(handle));
	record.method = method;

	std::vector<uint8_t> header;
	Put32(header, kLocalSignature);
	Put16(header, 20);
	Put16(header, 0);
	Put16(header, method);
	Put16(header, 0);
	Put16(header, 0);
	Put32(header, record.crc);
	Put32(header, record.stored);
	Put32(header, record.plain);
	Put16(header, static_cast<uint16_t>(name.size()));
	Put16(header, 0);

	fwrite(header.data(), 1, header.size(), handle);
	fwrite(name.data(), 1, name.size(), handle);

	if (!packed.empty())
		fwrite(packed.data(), 1, packed.size(), handle);

	m_records.push_back(record);
	++m_count;
	return true;
}

bool ZipArchive::Writer::AddFile(const std::string& name, const std::string& path, bool compress)
{
	std::vector<uint8_t> blob;

	if (!ReadWhole(path, blob))
	{
		snprintf(m_status, sizeof(m_status), "could not read %s", path.c_str());
		return false;
	}

	return Add(name, blob.data(), blob.size(), compress);
}

bool ZipArchive::Writer::Close()
{
	if (m_file == nullptr)
		return false;

	FILE* handle = static_cast<FILE*>(m_file);
	const uint32_t start = static_cast<uint32_t>(ftell(handle));

	for (const Record& record : m_records)
	{
		std::vector<uint8_t> entry;
		Put32(entry, kCentralSignature);
		Put16(entry, 20);
		Put16(entry, 20);
		Put16(entry, 0);
		Put16(entry, record.method);
		Put16(entry, 0);
		Put16(entry, 0);
		Put32(entry, record.crc);
		Put32(entry, record.stored);
		Put32(entry, record.plain);
		Put16(entry, static_cast<uint16_t>(record.name.size()));
		Put16(entry, 0);
		Put16(entry, 0);
		Put16(entry, 0);
		Put16(entry, 0);
		Put32(entry, 0);
		Put32(entry, record.offset);

		fwrite(entry.data(), 1, entry.size(), handle);
		fwrite(record.name.data(), 1, record.name.size(), handle);
	}

	const uint32_t size = static_cast<uint32_t>(ftell(handle)) - start;

	std::vector<uint8_t> end;
	Put32(end, kEndSignature);
	Put16(end, 0);
	Put16(end, 0);
	Put16(end, static_cast<uint16_t>(m_records.size()));
	Put16(end, static_cast<uint16_t>(m_records.size()));
	Put32(end, size);
	Put32(end, start);
	Put16(end, 0);

	fwrite(end.data(), 1, end.size(), handle);
	fclose(handle);

	m_file = nullptr;
	sprintf_s(m_status, "%d file(s) written", m_count);
	return true;
}

namespace {

constexpr uint64_t kDirectoryTail = 66000;

}

ZipArchive::Source::~Source()
{
	Close();
}

void ZipArchive::Source::Close()
{
	m_entries.clear();
	m_size = 0;
	m_data = nullptr;

	if (m_file == nullptr)
		return;

	fclose(static_cast<FILE*>(m_file));
	m_file = nullptr;
}

bool ZipArchive::Source::ReadAt(uint64_t offset, void* destination, size_t size)
{
	if (destination == nullptr || size == 0 || offset > m_size || static_cast<uint64_t>(size) > m_size - offset)
		return false;

	if (m_data != nullptr)
	{
		memcpy(destination, m_data + static_cast<size_t>(offset), size);
		return true;
	}

	if (m_file == nullptr)
		return false;

	FILE* const handle = static_cast<FILE*>(m_file);

	if (_fseeki64(handle, static_cast<__int64>(offset), SEEK_SET) != 0)
		return false;

	return fread(destination, 1, size, handle) == size;
}

bool ZipArchive::Source::OpenMemory(const uint8_t* data, size_t size)
{
	Close();

	if (data == nullptr || size == 0)
		return false;

	m_data = data;
	m_size = static_cast<uint64_t>(size);

	if (!ReadDirectory())
	{
		Close();
		return false;
	}

	return true;
}

bool ZipArchive::Source::ReadDirectory()
{
	if (m_size < 22)
		return false;

	const size_t window = static_cast<size_t>(m_size < kDirectoryTail ? m_size : kDirectoryTail);

	std::vector<uint8_t> tail(window);

	if (!ReadAt(m_size - window, tail.data(), tail.size()))
		return false;

	for (size_t at = window - 22 + 1; at-- > 0;)
	{
		if (Read32(tail.data() + at) != kEndSignature)
			continue;

		const uint32_t count = Read16(tail.data() + at + 10);
		const uint32_t length = Read32(tail.data() + at + 12);
		const uint32_t offset = Read32(tail.data() + at + 16);

		if (length == 0 || length > kMaxDirectoryBytes || count > kMaxEntries ||
			static_cast<uint64_t>(offset) > m_size || static_cast<uint64_t>(length) > m_size - offset)
		{
			return false;
		}

		std::vector<uint8_t> directory(length);

		if (!ReadAt(offset, directory.data(), directory.size()))
			return false;

		size_t walk = 0;

		for (uint32_t i = 0; i < count && directory.size() - walk >= 46; ++i)
		{
			if (Read32(directory.data() + walk) != kCentralSignature)
				break;

			const uint16_t madeBy = Read16(directory.data() + walk + 4);
			const uint16_t nameLength = Read16(directory.data() + walk + 28);
			const uint16_t extraLength = Read16(directory.data() + walk + 30);
			const uint16_t commentLength = Read16(directory.data() + walk + 32);
			const uint32_t extAttr = Read32(directory.data() + walk + 38);
			const size_t step = 46u + nameLength + extraLength + commentLength;

			if (directory.size() - walk < 46u + nameLength)
				break;

			Record record = {};
			record.flags = Read16(directory.data() + walk + 8);
			record.method = Read16(directory.data() + walk + 10);
			record.crc = Read32(directory.data() + walk + 16);
			record.stored = Read32(directory.data() + walk + 20);
			record.plain = Read32(directory.data() + walk + 24);
			record.local = Read32(directory.data() + walk + 42);
			record.symlink = (madeBy >> 8) == 3 && ((extAttr >> 16) & 0170000u) == 0120000u;
			record.name.assign(reinterpret_cast<const char*>(directory.data() + walk + 46),
				nameLength);

			m_entries.push_back(record);

			if (directory.size() - walk < step)
				break;

			walk += step;
		}

		return !m_entries.empty();
	}

	return false;
}

bool ZipArchive::Source::Open(const std::string& path)
{
	Close();

	FILE* handle = nullptr;

	if (fopen_s(&handle, path.c_str(), "rb") != 0 || handle == nullptr)
		return false;

	m_file = handle;

	if (_fseeki64(handle, 0, SEEK_END) != 0)
	{
		Close();
		return false;
	}

	const __int64 size = _ftelli64(handle);

	if (size <= 0)
	{
		Close();
		return false;
	}

	m_size = static_cast<uint64_t>(size);

	if (!ReadDirectory())
	{
		Close();
		return false;
	}

	return true;
}

const std::string& ZipArchive::Source::Name(int index) const
{
	static const std::string empty;

	if (index < 0 || index >= Count())
		return empty;

	return m_entries[index].name;
}

int ZipArchive::Source::Find(const std::string& name) const
{
	for (int i = 0; i < Count(); ++i)
	{
		if (m_entries[i].name == name)
			return i;
	}

	return -1;
}

bool ZipArchive::Source::Read(int index, std::vector<uint8_t>& out)
{
	out.clear();

	if (index < 0 || index >= Count())
		return false;

	const Record& record = m_entries[index];

	if (record.symlink || (record.flags & 1u) != 0)
		return false;

	if (record.stored > m_size || record.plain > kMaxEntryBytes)
		return false;

	uint8_t header[30] = {};

	if (!ReadAt(record.local, header, sizeof(header)) ||
		Read32(header) != kLocalSignature)
	{
		return false;
	}

	if ((Read16(header + 6) & 1u) != 0)
		return false;

	const uint64_t start = static_cast<uint64_t>(record.local) + 30u + Read16(header + 26) +
		Read16(header + 28);

	if (start > m_size || static_cast<uint64_t>(record.stored) > m_size - start)
		return false;

	if (record.method == kStored)
	{
		if (record.stored != record.plain)
			return false;

		out.resize(record.stored);

		if (record.stored != 0 && !ReadAt(start, out.data(), out.size()))
		{
			out.clear();
			return false;
		}

		if (Crc32(out.data(), out.size()) != record.crc)
		{
			out.clear();
			return false;
		}

		return true;
	}

	if (record.method != kDeflated)
		return false;

	std::vector<uint8_t> stored(record.stored);

	if (record.stored != 0 && !ReadAt(start, stored.data(), stored.size()))
		return false;

	if (!Deflate::Inflate(stored.data(), stored.size(), out, record.plain, kMaxEntryBytes) ||
		out.size() != record.plain || Crc32(out.data(), out.size()) != record.crc)
	{
		out.clear();
		return false;
	}

	return true;
}

bool ZipArchive::List(const std::string& path, std::vector<std::string>& outNames)
{
	Source source;

	if (!source.Open(path))
		return false;

	for (int i = 0; i < source.Count(); ++i)
		outNames.push_back(source.Name(i));

	return true;
}

bool ZipArchive::Extract(const std::string& path, const std::string& intoFolder, int& outFiles,
	char* status, int statusSize, Progress* progress)
{
	outFiles = 0;

	Source source;

	if (!source.Open(path))
	{
		SetStatus(status, statusSize, "that is not a zip, or it could not be read");
		return false;
	}

	int refused = 0;
	uint64_t totalBytes = 0;
	std::vector<uint8_t> data;

	for (int i = 0; i < source.Count(); ++i)
	{
		std::string name = source.Name(i);

		if (name.empty() || name.back() == '/' || name.back() == '\\')
			continue;

		if (!SafeName(name))
		{
			++refused;
			continue;
		}

		if (!source.Read(i, data))
			continue;

		if (kMaxTotalExtractBytes - totalBytes < data.size())
		{
			SetStatus(status, statusSize, "archive exceeds extraction size limit");
			return false;
		}

		totalBytes += data.size();

		std::string target = intoFolder;

		if (!target.empty() && target.back() != '\\')
			target.push_back('\\');

		for (char& c : name)
		{
			if (c == '/')
				c = '\\';
		}

		target += name;

		if (HasReparsePointAlong(intoFolder, target))
		{
			++refused;
			continue;
		}

		MakeFolders(target);

		if (HasReparsePointAlong(intoFolder, target))
		{
			++refused;
			continue;
		}

		FILE* handle = nullptr;

		if (fopen_s(&handle, target.c_str(), "wb") != 0 || handle == nullptr)
			continue;

		if (!data.empty())
			fwrite(data.data(), 1, data.size(), handle);

		fclose(handle);
		++outFiles;

		if (progress != nullptr && !progress->OnEntry(i + 1, source.Count()))
		{
			SetStatus(status, statusSize, "cancelled");
			return false;
		}
	}

	if (status != nullptr && statusSize > 0)
	{
		if (refused > 0)
		{
			snprintf(status, static_cast<size_t>(statusSize), "%d file(s) extracted, %d refused for their path",
				outFiles, refused);
		}
		else
		{
			snprintf(status, static_cast<size_t>(statusSize), "%d file(s) extracted", outFiles);
		}
	}

	return outFiles > 0;
}
