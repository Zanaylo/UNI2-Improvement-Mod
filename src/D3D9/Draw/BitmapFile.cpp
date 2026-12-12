#include "D3D9/Draw/BitmapFile.h"

#include "Core/utils.h"

#include <cstddef>
#include <cstdio>
#include <string>

namespace {

constexpr WORD kBitmapMagic = 0x4d42;
constexpr WORD kBitsPerPixel = 32;

#pragma pack(push, 1)
struct BitmapHeader
{
	WORD magic;
	DWORD fileSize;
	DWORD reserved;
	DWORD dataOffset;
	DWORD infoSize;
	LONG width;
	LONG height;
	WORD planes;
	WORD bitsPerPixel;
	DWORD compression;
	DWORD imageSize;
	LONG xPerMeter;
	LONG yPerMeter;
	DWORD coloursUsed;
	DWORD coloursImportant;
};
#pragma pack(pop)

}

bool BitmapFile::Write(const char* leaf, const void* pixels, int pitch, UINT width, UINT height)
{
	const std::string path = GetModRootPath(leaf);
	FILE* file = nullptr;

	if (fopen_s(&file, path.c_str(), "wb") != 0 || file == nullptr)
		return false;

	const DWORD rowBytes = width * sizeof(DWORD);
	BitmapHeader header = {};
	header.magic = kBitmapMagic;
	header.dataOffset = sizeof(BitmapHeader);
	header.fileSize = header.dataOffset + rowBytes * height;
	header.infoSize = sizeof(BitmapHeader) - offsetof(BitmapHeader, infoSize);
	header.width = static_cast<LONG>(width);
	header.height = -static_cast<LONG>(height);
	header.planes = 1;
	header.bitsPerPixel = kBitsPerPixel;
	header.imageSize = rowBytes * height;

	fwrite(&header, sizeof(header), 1, file);

	const auto* rows = static_cast<const unsigned char*>(pixels);
	for (UINT y = 0; y < height; ++y)
		fwrite(rows + y * pitch, rowBytes, 1, file);

	fclose(file);
	return true;
}
