#include "Network/BulkRle.h"

#include <cstring>

namespace BulkRle {

namespace {

constexpr size_t kMaxRun = 128;

}

uint32_t Crc32(const uint8_t* data, size_t length)
{
	if (data == nullptr && length != 0)
		return 0;

	uint32_t crc = 0xffffffffu;

	for (size_t i = 0; i < length; ++i)
	{
		crc ^= static_cast<uint32_t>(data[i]);

		for (int bit = 0; bit < 8; ++bit)
		{
			const uint32_t mask = 0u - (crc & 1u);
			crc = (crc >> 1) ^ (0xedb88320u & mask);
		}
	}

	return ~crc;
}

bool Encode(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstCap, size_t& outLen)
{
	outLen = 0;

	if (src == nullptr || dst == nullptr || srcLen == 0 || srcLen > kMaxRawBytes)
		return false;

	size_t inPos = 0;
	size_t outPos = 0;

	while (inPos < srcLen)
	{
		size_t runLen = 1;
		const uint8_t byte = src[inPos];

		while (inPos + runLen < srcLen && runLen < kMaxRun && src[inPos + runLen] == byte)
			++runLen;

		if (runLen >= 3)
		{
			if (outPos + 2 > dstCap)
				return false;

			dst[outPos++] = static_cast<uint8_t>(0x80u | (runLen - 1));
			dst[outPos++] = byte;
			inPos += runLen;
			continue;
		}

		const size_t litStart = inPos;
		size_t litLen = 0;

		while (inPos < srcLen && litLen < kMaxRun)
		{
			size_t ahead = 1;
			while (inPos + ahead < srcLen && ahead < 3 && src[inPos + ahead] == src[inPos])
				++ahead;

			if (ahead >= 3 && litLen > 0)
				break;

			++inPos;
			++litLen;
		}

		if (outPos + 1 + litLen > dstCap)
			return false;

		dst[outPos++] = static_cast<uint8_t>(litLen - 1);
		memcpy(dst + outPos, src + litStart, litLen);
		outPos += litLen;
	}

	outLen = outPos;
	return true;
}

bool Decode(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstCap, size_t& outLen)
{
	outLen = 0;

	if (src == nullptr || dst == nullptr || srcLen == 0 || dstCap == 0 || dstCap > kMaxRawBytes)
		return false;

	size_t inPos = 0;
	size_t outPos = 0;

	while (inPos < srcLen)
	{
		const uint8_t control = src[inPos++];
		const size_t count = static_cast<size_t>(control & 0x7fu) + 1;

		if (count > dstCap - outPos)
			return false;

		if ((control & 0x80u) != 0)
		{
			if (inPos >= srcLen)
				return false;

			const uint8_t value = src[inPos++];
			memset(dst + outPos, value, count);
			outPos += count;
		}
		else
		{
			if (count > srcLen - inPos)
				return false;

			memcpy(dst + outPos, src + inPos, count);
			inPos += count;
			outPos += count;
		}
	}

	outLen = outPos;
	return outPos > 0;
}

size_t ComputeTrimmedSize(uint32_t part1Len, uint32_t part2Len, uint32_t packedFlag, uint32_t currentTotal)
{
	if (packedFlag != 1 || currentTotal != kMaxRawBytes)
		return currentTotal;

	if (part1Len == 0 || part1Len >= kMaxRawBytes || part2Len >= kMaxRawBytes)
		return currentTotal;

	const uint64_t realSize = static_cast<uint64_t>(part1Len) + static_cast<uint64_t>(part2Len) + 1u;

	if (realSize == 0 || realSize > kMaxRawBytes)
		return currentTotal;

	return static_cast<size_t>(realSize);
}

void Reassembler::Reset()
{
	m_peer = 0;
	m_seq = 0;
	m_chunkCount = 0;
	m_rawSize = 0;
	m_rawCrc32 = 0;
	m_receivedMask = 0;
	m_totalEncoded = 0;
	memset(m_chunkLengths, 0, sizeof(m_chunkLengths));
}

Reassembler::Status Reassembler::AddChunk(uint64_t peer, uint16_t seq, uint8_t chunkIndex, uint8_t chunkCount,
	uint32_t rawSize, uint32_t rawCrc32, const uint8_t* payload, size_t payloadLen)
{
	if (peer == 0 || payload == nullptr || payloadLen == 0 || payloadLen > kMaxChunkPayload)
		return Status_Invalid;

	if (chunkCount == 0 || chunkCount > kMaxChunks || chunkIndex >= chunkCount)
		return Status_Invalid;

	if (rawSize == 0 || rawSize > kMaxRawBytes)
		return Status_Invalid;

	if (m_peer != peer || m_seq != seq || m_chunkCount != chunkCount ||
		m_rawSize != rawSize || m_rawCrc32 != rawCrc32)
	{
		Reset();
		m_peer = peer;
		m_seq = seq;
		m_chunkCount = chunkCount;
		m_rawSize = rawSize;
		m_rawCrc32 = rawCrc32;
	}

	const uint32_t bit = 1u << chunkIndex;

	if ((m_receivedMask & bit) == 0)
	{
		memcpy(m_chunks[chunkIndex], payload, payloadLen);
		m_chunkLengths[chunkIndex] = static_cast<uint16_t>(payloadLen);
		m_receivedMask |= bit;
		m_totalEncoded += payloadLen;
	}

	const uint32_t allMask = (1u << chunkCount) - 1u;
	return m_receivedMask == allMask ? Status_Complete : Status_Incomplete;
}

bool Reassembler::DecodeAndVerify(uint8_t* outRaw, size_t outCap, size_t& outRawLen) const
{
	outRawLen = 0;

	if (outRaw == nullptr || m_chunkCount == 0 || m_chunkCount > kMaxChunks ||
		m_rawSize == 0 || m_rawSize > kMaxRawBytes || outCap < m_rawSize)
	{
		return false;
	}

	const uint32_t allMask = (1u << m_chunkCount) - 1u;

	if (m_receivedMask != allMask || m_totalEncoded == 0 || m_totalEncoded > kMaxEncodedBytes)
		return false;

	uint8_t assembled[kMaxEncodedBytes] = {};
	size_t offset = 0;

	for (uint8_t i = 0; i < m_chunkCount; ++i)
	{
		const size_t len = m_chunkLengths[i];

		if (len == 0 || len > kMaxChunkPayload || len > sizeof(assembled) - offset)
			return false;

		memcpy(assembled + offset, m_chunks[i], len);
		offset += len;
	}

	size_t decodedLen = 0;

	if (!Decode(assembled, offset, outRaw, m_rawSize, decodedLen))
		return false;

	if (decodedLen != m_rawSize)
		return false;

	if (Crc32(outRaw, decodedLen) != m_rawCrc32)
		return false;

	outRawLen = decodedLen;
	return true;
}

}
