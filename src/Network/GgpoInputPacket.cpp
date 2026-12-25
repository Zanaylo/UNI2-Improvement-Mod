#include "Network/GgpoInputPacket.h"

#include "Game/Engine/GameOffsets.h"

namespace {

namespace Code = GameOffsets;

constexpr int kIndexBits = 16;
constexpr size_t kBitsPerByte = 8;

class BitReader
{
public:
	BitReader(const uint8_t* bytes, size_t bits) : m_bytes(bytes), m_bits(bits) {}

	bool HasLeft(size_t bits) const { return m_bits - m_at >= bits; }

	bool Next()
	{
		const bool on = (m_bytes[m_at / kBitsPerByte] >> m_at % kBitsPerByte & 1) != 0;
		++m_at;
		return on;
	}

	uint32_t NextIndex()
	{
		uint32_t index = 0;

		for (int i = 0; i < kIndexBits; ++i)
			index |= static_cast<uint32_t>(Next()) << i;

		return index;
	}

private:
	const uint8_t* m_bytes;
	size_t m_bits;
	size_t m_at = 0;
};

bool FrameStaysInside(BitReader& reader, size_t inputBits)
{
	constexpr size_t kChangeBits = 1 + kIndexBits;

	while (reader.HasLeft(1))
	{
		if (!reader.Next())
			return true;

		if (!reader.HasLeft(kChangeBits))
			return false;

		reader.Next();

		if (reader.NextIndex() >= inputBits)
			return false;
	}

	return false;
}

}

// The game sets the bit each change names without checking its 16-bit index, so one packet could write up to 8 KB past
// the 32-byte input, inside the heap.
bool GgpoInputPacket::IsWellFormed(const uint8_t* packet, size_t size)
{
	if (size < Code::kGgpoInputBitsAt)
		return false;

	const size_t bits = packet[Code::kGgpoInputBitCountAt] << 8 | packet[Code::kGgpoInputBitCountAt + 1];
	const size_t inputBytes = packet[Code::kGgpoInputSizeAt];
	const bool startsBelowZero = (packet[Code::kGgpoInputStartFrameAt] & 0x80) != 0;

	if (bits == 0)
		return true;

	if (inputBytes > Code::kGgpoMostInputBytes || startsBelowZero ||
		size - Code::kGgpoInputBitsAt < (bits + kBitsPerByte - 1) / kBitsPerByte)
	{
		return false;
	}

	BitReader reader(packet + Code::kGgpoInputBitsAt, bits);

	while (reader.HasLeft(1))
	{
		if (!FrameStaysInside(reader, inputBytes * kBitsPerByte))
			return false;
	}

	return true;
}
