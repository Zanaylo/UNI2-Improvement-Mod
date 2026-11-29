#include "Palette/PaletteFile.h"

#include "Core/FileSystem.h"
#include "Core/logger.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

constexpr uint32_t kPalHeader[4] = { 0x0000ffff, 1, 0, 1 };
constexpr int kPalHeaderBytes = 16;

constexpr char kTrailerMagic[8] = { 'U', 'N', 'I', '2', 'I', 'M', 'P', 'L' };
constexpr char kEffectMagic[4] = { 'U', 'I', '2', 'E' };

struct Trailer
{
	char magic[8];
	PaletteFile::Info info;
};

constexpr char kLegacyMagic[4] = { 'U', 'I', 'P', 'L' };

struct LegacyHeader
{
	char magic[4];
	int32_t version;
	PaletteFile::Info info;
};

void NameFromPath(const std::string& path, char* out, int size)
{
	const size_t slash = path.find_last_of("\\/");
	const size_t dot = path.find_last_of('.');

	const size_t start = slash == std::string::npos ? 0 : slash + 1;
	const size_t end = dot == std::string::npos || dot < start ? path.size() : dot;

	const std::string name = path.substr(start, end - start);
	strncpy_s(out, size, name.c_str(), _TRUNCATE);
}

size_t PaletteStart(const uint8_t* data, size_t size)
{
	uint32_t count = 0;
	memcpy(&count, data, sizeof(count));

	if (count > 0 && static_cast<size_t>(count) * PaletteFile::kBytes + 4 <= size)
		return 4;

	memcpy(&count, data + 12, sizeof(count));

	if (count > 0 && static_cast<size_t>(count) * PaletteFile::kBytes + kPalHeaderBytes <= size)
		return kPalHeaderBytes;

	return 0;
}

bool ReadLegacyEffectBlock(const uint8_t* data, size_t size, size_t from, uint8_t* effectColors,
	bool& outHasEffect)
{
	if (size < from || size - from < static_cast<size_t>(PaletteFile::kBytes))
		return false;

	if (effectColors == nullptr)
		return true;

	memcpy(effectColors, data + from, PaletteFile::kBytes);
	outHasEffect = true;
	return true;
}

size_t ReadCompactEffectBlock(const uint8_t* data, size_t size, size_t from, uint8_t* effectColors,
	bool& outHasEffect)
{
	constexpr size_t kBlockHead = sizeof(kEffectMagic) + sizeof(uint16_t);

	if (size < from + kBlockHead || memcmp(data + from, kEffectMagic, sizeof(kEffectMagic)) != 0)
		return 0;

	uint16_t count = 0;
	memcpy(&count, data + from + sizeof(kEffectMagic), sizeof(count));

	const size_t recordBytes = static_cast<size_t>(count) * 4;
	if (from + kBlockHead + recordBytes > size)
		return 0;

	const uint8_t* const records = data + from + kBlockHead;

	for (int i = 0; effectColors != nullptr && i < count; ++i)
	{
		const uint8_t* const record = records + i * 4;
		uint8_t* const entry = effectColors + record[0] * 4;
		entry[0] = record[1];
		entry[1] = record[2];
		entry[2] = record[3];
		entry[3] = 255;
	}

	if (effectColors != nullptr && count > 0)
		outHasEffect = true;

	return kBlockHead + recordBytes;
}

bool ReadTrailer(const uint8_t* data, size_t size, size_t from, PaletteFile::Info& info)
{
	if (size < from || size - from < sizeof(Trailer))
		return false;

	Trailer trailer = {};
	memcpy(&trailer, data + from, sizeof(trailer));

	if (memcmp(trailer.magic, kTrailerMagic, sizeof(kTrailerMagic)) != 0)
		return false;

	info = trailer.info;
	return true;
}

bool ParseLegacy(const uint8_t* data, uint8_t* colors, PaletteFile::Info& info)
{
	LegacyHeader header = {};
	memcpy(&header, data, sizeof(header));

	if (memcmp(header.magic, kLegacyMagic, sizeof(kLegacyMagic)) != 0)
		return false;

	info = header.info;
	memcpy(colors, data + sizeof(header), PaletteFile::kBytes);
	return true;
}

bool ParseCounted(const uint8_t* data, size_t size, uint8_t* colors, PaletteFile::Info& info,
	uint8_t* effectColors, bool& outHasEffect)
{
	const size_t start = PaletteStart(data, size);

	if (start == 0)
		return false;

	memcpy(colors, data + start, PaletteFile::kBytes);

	uint32_t count = 0;
	memcpy(&count, data + (start == 4 ? 0 : 12), sizeof(count));

	size_t after = start + PaletteFile::kBytes;

	if (count >= 2)
		after += ReadLegacyEffectBlock(data, size, after, effectColors, outHasEffect) ? PaletteFile::kBytes : 0;
	else
		after += ReadCompactEffectBlock(data, size, after, effectColors, outHasEffect);

	ReadTrailer(data, size, after, info);
	return true;
}

bool WriteEffectBlock(FILE* file, const uint8_t* effectColors)
{
	uint16_t count = 0;
	for (int i = 1; i < PaletteFile::kColors; ++i)
		count += effectColors[i * 4 + 3] == 255 ? 1 : 0;

	if (count == 0)
		return true;

	if (fwrite(kEffectMagic, 1, sizeof(kEffectMagic), file) != sizeof(kEffectMagic))
		return false;

	if (fwrite(&count, 1, sizeof(count), file) != sizeof(count))
		return false;

	for (int i = 1; i < PaletteFile::kColors; ++i)
	{
		if (effectColors[i * 4 + 3] != 255)
			continue;

		const uint8_t record[4] = { static_cast<uint8_t>(i), effectColors[i * 4 + 0],
			effectColors[i * 4 + 1], effectColors[i * 4 + 2] };

		if (fwrite(record, 1, sizeof(record), file) != sizeof(record))
			return false;
	}

	return true;
}

}

std::string PaletteFile::CompanionOf(const std::string& file)
{
	const size_t dot = file.find_last_of('.');

	return (dot == std::string::npos ? file : file.substr(0, dot)) + "_p1" + kExtension;
}

bool PaletteFile::IsCompanion(const char* file)
{
	if (file == nullptr)
		return false;

	const std::string name = file;
	const size_t dot = name.find_last_of('.');

	if (dot == std::string::npos || dot < 3)
		return false;

	return name[dot - 3] == '_' && name[dot - 2] == 'p'
		&& name[dot - 1] >= '0' && name[dot - 1] <= '9';
}

bool PaletteFile::Parse(const uint8_t* data, size_t size, uint8_t* colors, Info& info, uint8_t* effectColors,
	bool* outHasEffect)
{
	if (outHasEffect != nullptr)
		*outHasEffect = false;

	if (data == nullptr || colors == nullptr)
		return false;

	memset(&info, 0, sizeof(info));

	if (size == static_cast<size_t>(kBytes))
	{
		memcpy(colors, data, kBytes);
		return true;
	}

	if (size == sizeof(LegacyHeader) + kBytes)
		return ParseLegacy(data, colors, info);

	if (size <= static_cast<size_t>(kPalHeaderBytes))
		return false;

	bool hasEffect = false;
	const bool ok = ParseCounted(data, size, colors, info, effectColors, hasEffect);

	if (outHasEffect != nullptr)
		*outHasEffect = ok && hasEffect;

	return ok;
}

bool PaletteFile::Load(const std::string& path, uint8_t* colors, Info& info, uint8_t* effectColors,
	bool* outHasEffect)
{
	if (outHasEffect != nullptr)
		*outHasEffect = false;

	std::vector<uint8_t> bytes;

	if (colors == nullptr || !ReadWholeFile(path, bytes))
		return false;

	if (!Parse(bytes.data(), bytes.size(), colors, info, effectColors, outHasEffect))
	{
		LOG("palette file: '%s' is %zu bytes and is not a palette", path.c_str(), bytes.size());
		return false;
	}

	if (info.name[0] == '\0')
		NameFromPath(path, info.name, sizeof(info.name));

	return true;
}

bool PaletteFile::Save(const std::string& path, const uint8_t* colors, const Info& info,
	const uint8_t* effectColors)
{
	if (colors == nullptr)
		return false;

	FILE* file = nullptr;
	if (fopen_s(&file, path.c_str(), "wb") != 0 || file == nullptr)
		return false;

	uint32_t header[4] = {};
	memcpy(header, kPalHeader, sizeof(header));

	bool ok =
		fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
		fwrite(colors, 1, kBytes, file) == kBytes;

	if (ok && effectColors != nullptr)
		ok = WriteEffectBlock(file, effectColors);

	if (ok)
	{
		Trailer trailer = {};
		memcpy(trailer.magic, kTrailerMagic, sizeof(kTrailerMagic));
		trailer.info = info;

		ok = fwrite(&trailer, 1, sizeof(trailer), file) == sizeof(trailer);
	}

	fclose(file);
	return ok;
}
