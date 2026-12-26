#include "Game/Patches/PatchDelta.h"

#include <array>
#include <cstring>

namespace {

constexpr char kMagic[] = "IMDELTA1";
constexpr size_t kMagicBytes = sizeof(kMagic) - 1;
constexpr uint32_t kLiteral = 0xFFFFFFFF;
constexpr uint32_t kMaxOutputBytes = 256u * 1024u * 1024u;

class Reader
{
public:
	explicit Reader(const std::vector<uint8_t>& data) : m_data(data) {}

	bool Take(size_t size, const uint8_t*& out)
	{
		if (size > m_data.size() - m_at)
			return false;

		out = m_data.data() + m_at;
		m_at += size;
		return true;
	}

	bool Dword(uint32_t& out)
	{
		const uint8_t* bytes = nullptr;

		if (!Take(sizeof(out), bytes))
			return false;

		memcpy(&out, bytes, sizeof(out));
		return true;
	}

private:
	const std::vector<uint8_t>& m_data;
	size_t m_at = 0;
};

uint32_t Crc32(const std::vector<uint8_t>& data)
{
	static const std::array<uint32_t, 256> table = []
	{
		std::array<uint32_t, 256> values = {};

		for (uint32_t i = 0; i < values.size(); ++i)
		{
			uint32_t value = i;

			for (int bit = 0; bit < 8; ++bit)
				value = (value & 1) != 0 ? 0xEDB88320u ^ (value >> 1) : value >> 1;

			values[i] = value;
		}

		return values;
	}();

	uint32_t crc = 0xFFFFFFFF;

	for (const uint8_t byte : data)
		crc = table[(crc ^ byte) & 0xFF] ^ (crc >> 8);

	return ~crc;
}

bool ReadBaseName(Reader& reader, std::string& out)
{
	const uint8_t* magic = nullptr;
	const uint8_t* name = nullptr;
	uint32_t length = 0;

	if (!reader.Take(kMagicBytes, magic) || memcmp(magic, kMagic, kMagicBytes) != 0)
		return false;

	if (!reader.Dword(length) || !reader.Take(length, name))
		return false;

	out.assign(reinterpret_cast<const char*>(name), length);
	return true;
}

}

bool PatchDelta::IsDelta(const std::string& path)
{
	const size_t length = strlen(kSuffix);

	return path.size() > length && path.compare(path.size() - length, length, kSuffix) == 0;
}

bool PatchDelta::BaseOf(const std::vector<uint8_t>& delta, std::string& folder, std::string& file)
{
	Reader reader(delta);
	std::string name;

	if (!ReadBaseName(reader, name))
		return false;

	const size_t slash = name.find_last_of('\\');

	if (slash == std::string::npos)
		return false;

	folder = name.substr(0, slash);
	file = name.substr(slash + 1);
	return true;
}

bool PatchDelta::Apply(const std::vector<uint8_t>& delta, const std::vector<uint8_t>& base,
	std::vector<uint8_t>& out)
{
	out.clear();

	Reader reader(delta);
	std::string name;
	uint32_t baseSize = 0;
	uint32_t baseCrc = 0;
	uint32_t size = 0;
	uint32_t pieces = 0;

	if (!ReadBaseName(reader, name) || !reader.Dword(baseSize) || !reader.Dword(baseCrc) ||
		!reader.Dword(size) || !reader.Dword(pieces))
	{
		return false;
	}

	if (size > kMaxOutputBytes || base.size() != baseSize || Crc32(base) != baseCrc)
		return false;

	std::vector<uint8_t> built;
	built.reserve(size);

	for (uint32_t i = 0; i < pieces; ++i)
	{
		uint32_t start = 0;
		uint32_t length = 0;

		if (!reader.Dword(start) || !reader.Dword(length) || length > size - built.size())
			return false;

		const uint8_t* from = nullptr;

		if (start == kLiteral)
		{
			if (!reader.Take(length, from))
				return false;
		}
		else
		{
			if (start > base.size() || length > base.size() - start)
				return false;

			from = base.data() + start;
		}

		built.insert(built.end(), from, from + length);
	}

	if (built.size() != size)
		return false;

	out.swap(built);
	return true;
}
