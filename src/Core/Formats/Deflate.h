#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace Deflate
{
	constexpr size_t kDefaultMaxOutput = 64 * 1024 * 1024;

	bool Inflate(const uint8_t* source, size_t size, std::vector<uint8_t>& out, size_t expected = 0,
		size_t maxOutput = kDefaultMaxOutput);
	bool Gunzip(const uint8_t* source, size_t size, std::vector<uint8_t>& out, size_t expected = 0,
		size_t maxOutput = kDefaultMaxOutput);
	bool Compress(const uint8_t* source, size_t size, std::vector<uint8_t>& out);
	bool Gzip(const uint8_t* source, size_t size, std::vector<uint8_t>& out);
	bool Zlib(const uint8_t* source, size_t size, std::vector<uint8_t>& out);

	uint32_t Crc32(const uint8_t* source, size_t size);
	uint32_t Adler32(const uint8_t* source, size_t size);
}
