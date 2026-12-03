#pragma once

#include <cstddef>
#include <cstdint>

namespace BulkRle
{
	constexpr size_t kMaxRawBytes = 0xf000;
	constexpr size_t kMaxEncodedBytes = kMaxRawBytes + (kMaxRawBytes / 128) + 16;
	constexpr size_t kMaxChunkPayload = 3840;
	constexpr int kMaxChunks = 17;

	uint32_t Crc32(const uint8_t* data, size_t length);

	bool Encode(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstCap, size_t& outLen);
	bool Decode(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstCap, size_t& outLen);

	size_t ComputeTrimmedSize(uint32_t part1Len, uint32_t part2Len, uint32_t packedFlag, uint32_t currentTotal);

	class Reassembler
	{
	public:
		enum Status
		{
			Status_Invalid,
			Status_Incomplete,
			Status_Complete
		};

		void Reset();

		Status AddChunk(uint64_t peer, uint16_t seq, uint8_t chunkIndex, uint8_t chunkCount,
			uint32_t rawSize, uint32_t rawCrc32, const uint8_t* payload, size_t payloadLen);

		bool DecodeAndVerify(uint8_t* outRaw, size_t outCap, size_t& outRawLen) const;

		uint64_t Peer() const { return m_peer; }
		uint16_t Seq() const { return m_seq; }
		uint32_t RawSize() const { return m_rawSize; }
		uint32_t RawCrc32() const { return m_rawCrc32; }
		size_t EncodedBytes() const { return m_totalEncoded; }

	private:
		uint64_t m_peer = 0;
		uint16_t m_seq = 0;
		uint8_t m_chunkCount = 0;
		uint32_t m_rawSize = 0;
		uint32_t m_rawCrc32 = 0;
		uint32_t m_receivedMask = 0;
		size_t m_totalEncoded = 0;
		uint16_t m_chunkLengths[kMaxChunks] = {};
		uint8_t m_chunks[kMaxChunks][kMaxChunkPayload] = {};
	};
}
