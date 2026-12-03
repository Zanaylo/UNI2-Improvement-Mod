#include "Game/Replays/CompactReplay.h"

#include "Core/Formats/Deflate.h"
#include "Game/Replays/ReplayRecord.h"

#include <cstring>

namespace {

constexpr char kPayloadMagic[16] = "MBTLReplayFile";
constexpr size_t kPayloadHeaderBytes = 0xDC;
constexpr size_t kRoundRngDwords = 32;
constexpr size_t kRoundRngBytes = kRoundRngDwords * sizeof(uint32_t);
constexpr size_t kRoundHeaderBytes = kRoundRngBytes + 3 * sizeof(uint32_t);
constexpr size_t kRoundTrackCount = 4;
constexpr size_t kRoundPostBytes = 2 * sizeof(uint32_t);
constexpr size_t kRoundTailDwords = 2 * 301 + 4 * 34;
constexpr size_t kRoundTailBytes = kRoundTailDwords * sizeof(uint32_t);
constexpr uint32_t kRoundPostSizeMarker = static_cast<uint32_t>(kRoundTailBytes + kRoundPostBytes);

constexpr uint8_t kFlagDeflated = 1u << 0;
constexpr uint8_t kMaxRounds = 16;
constexpr uint32_t kMaxTrackEntries = 65535u;
constexpr size_t kMaxInnerBytes = 512 * 1024;

// Constant struct-size markers written by UNI2's round serializer (FUN_00619f60).
struct FixedTailMarker
{
	uint16_t dwordIndex;
	uint32_t value;
};

constexpr FixedTailMarker kFixedTailMarkers[] = {
	{ 0,   0x4b4u },
	{ 301, 0x4b4u },
	{ 602, 0x88u  },
	{ 636, 0x88u  },
	{ 670, 0x88u  },
	{ 704, 0x88u  },
};

struct OuterHeader
{
	char magic[4];
	uint8_t formatVersion;
	uint8_t flags;
	uint8_t roundCount;
	uint8_t reserved;
	uint16_t recordVersion;
	uint8_t chara[2];
	uint32_t innerCrc32;
};

static_assert(sizeof(OuterHeader) == 16, "CompactReplay outer header must stay 16 bytes");

void SetError(std::string* outError, const char* message)
{
	if (outError != nullptr)
		*outError = message;
}

uint32_t ReadU32(const uint8_t* ptr)
{
	uint32_t value = 0;
	memcpy(&value, ptr, sizeof(value));
	return value;
}

uint16_t ReadU16(const uint8_t* ptr)
{
	uint16_t value = 0;
	memcpy(&value, ptr, sizeof(value));
	return value;
}

void WriteU32(uint8_t* ptr, uint32_t value)
{
	memcpy(ptr, &value, sizeof(value));
}

void AppendU8(std::vector<uint8_t>& out, uint8_t value)
{
	out.push_back(value);
}

void AppendU16(std::vector<uint8_t>& out, uint16_t value)
{
	const size_t at = out.size();
	out.resize(at + sizeof(value));
	memcpy(out.data() + at, &value, sizeof(value));
}

void AppendU32(std::vector<uint8_t>& out, uint32_t value)
{
	const size_t at = out.size();
	out.resize(at + sizeof(value));
	memcpy(out.data() + at, &value, sizeof(value));
}

void AppendVarU32(std::vector<uint8_t>& out, uint32_t value)
{
	while (value >= 0x80u)
	{
		out.push_back(static_cast<uint8_t>((value & 0x7fu) | 0x80u));
		value >>= 7;
	}
	out.push_back(static_cast<uint8_t>(value));
}

class Reader
{
public:
	Reader(const uint8_t* data, size_t size) : m_data(data), m_size(size) {}

	size_t Remaining() const { return m_size - m_pos; }
	size_t Position() const { return m_pos; }

	bool ReadU8(uint8_t& out)
	{
		if (Remaining() < 1)
			return false;
		out = m_data[m_pos++];
		return true;
	}

	bool ReadU16(uint16_t& out)
	{
		if (Remaining() < sizeof(out))
			return false;
		out = ::ReadU16(m_data + m_pos);
		m_pos += sizeof(out);
		return true;
	}

	bool ReadU32(uint32_t& out)
	{
		if (Remaining() < sizeof(out))
			return false;
		out = ::ReadU32(m_data + m_pos);
		m_pos += sizeof(out);
		return true;
	}

	bool ReadVarU32(uint32_t& out)
	{
		uint32_t result = 0;
		int shift = 0;

		for (int i = 0; i < 5; ++i)
		{
			uint8_t byte = 0;
			if (!ReadU8(byte))
				return false;

			result |= static_cast<uint32_t>(byte & 0x7fu) << shift;
			if ((byte & 0x80u) == 0)
			{
				out = result;
				return true;
			}
			shift += 7;
		}

		return false;
	}

	bool ReadBytes(uint8_t* dst, size_t count)
	{
		if (Remaining() < count)
			return false;
		if (count > 0)
			memcpy(dst, m_data + m_pos, count);
		m_pos += count;
		return true;
	}

	const uint8_t* Consume(size_t count)
	{
		if (Remaining() < count)
			return nullptr;
		const uint8_t* const ptr = m_data + m_pos;
		m_pos += count;
		return ptr;
	}

private:
	const uint8_t* m_data;
	size_t m_size;
	size_t m_pos = 0;
};

void PackDurationsNibbles(const std::vector<uint8_t>& durations, std::vector<uint8_t>& out)
{
	uint8_t pending = 0;
	bool hasHigh = false;

	const auto pushNibble = [&](uint8_t nibble)
	{
		if (!hasHigh)
		{
			pending = static_cast<uint8_t>((nibble & 0x0fu) << 4);
			hasHigh = true;
		}
		else
		{
			out.push_back(static_cast<uint8_t>(pending | (nibble & 0x0fu)));
			hasHigh = false;
		}
	};

	for (uint8_t d : durations)
	{
		if (d < 15u)
		{
			pushNibble(d);
		}
		else
		{
			pushNibble(15u);
			pushNibble(static_cast<uint8_t>((d >> 4) & 0x0fu));
			pushNibble(static_cast<uint8_t>(d & 0x0fu));
		}
	}

	if (hasHigh)
		out.push_back(pending);
}

bool UnpackDurationsNibbles(Reader& reader, size_t count, std::vector<uint8_t>& out)
{
	out.clear();
	out.reserve(count);

	uint8_t currentByte = 0;
	bool hasLow = false;

	const auto nextNibble = [&](uint8_t& nibble) -> bool
	{
		if (!hasLow)
		{
			if (!reader.ReadU8(currentByte))
				return false;
			nibble = static_cast<uint8_t>((currentByte >> 4) & 0x0fu);
			hasLow = true;
			return true;
		}

		nibble = static_cast<uint8_t>(currentByte & 0x0fu);
		hasLow = false;
		return true;
	};

	for (size_t i = 0; i < count; ++i)
	{
		uint8_t first = 0;
		if (!nextNibble(first))
			return false;

		if (first < 15u)
		{
			out.push_back(first);
		}
		else
		{
			uint8_t hi = 0;
			uint8_t lo = 0;
			if (!nextNibble(hi) || !nextNibble(lo))
				return false;
			out.push_back(static_cast<uint8_t>((hi << 4) | lo));
		}
	}

	return true;
}

uint32_t ExpectedTailDefault(uint16_t dwordIndex)
{
	for (const FixedTailMarker& marker : kFixedTailMarkers)
	{
		if (marker.dwordIndex == dwordIndex)
			return marker.value;
	}
	return 0;
}

struct RoundMeta
{
	uint8_t rngCount = 0;
	uint32_t rng[kRoundRngDwords] = {};
	uint32_t roundFlags[3] = {};
	uint16_t trackCount[2] = {};
	std::vector<std::pair<uint16_t, uint32_t>> sparseTail;
};

bool DecodeInner(const uint8_t* compact, size_t compactSize, OuterHeader& outHeader,
	std::vector<uint8_t>& outInner, std::string* outError)
{
	if (!CompactReplay::IsCompact(compact, compactSize))
	{
		SetError(outError, "not a compact replay");
		return false;
	}

	memcpy(&outHeader, compact, sizeof(outHeader));

	if (outHeader.formatVersion != CompactReplay::kFormatVersion)
	{
		SetError(outError, "unsupported compact replay format version");
		return false;
	}

	if (outHeader.roundCount == 0 || outHeader.roundCount > kMaxRounds)
	{
		SetError(outError, "invalid round count in compact replay");
		return false;
	}

	const uint8_t* const body = compact + sizeof(OuterHeader);
	const size_t bodySize = compactSize - sizeof(OuterHeader);

	if ((outHeader.flags & kFlagDeflated) != 0)
	{
		if (!Deflate::Inflate(body, bodySize, outInner, kMaxInnerBytes) || outInner.empty())
		{
			SetError(outError, "compact replay deflate stream is damaged");
			return false;
		}
	}
	else
	{
		if (bodySize == 0 || bodySize > kMaxInnerBytes)
		{
			SetError(outError, "compact replay body size out of range");
			return false;
		}
		outInner.assign(body, body + bodySize);
	}

	if (Deflate::Crc32(outInner.data(), outInner.size()) != outHeader.innerCrc32)
	{
		SetError(outError, "compact replay checksum mismatch");
		return false;
	}

	return true;
}

SYSTEMTIME DefaultTimestamp(const SYSTEMTIME& provided)
{
	if (provided.wYear != 0)
		return provided;

	SYSTEMTIME fallback = {};
	fallback.wYear = 2026;
	fallback.wMonth = 1;
	fallback.wDay = 1;
	return fallback;
}

}

bool CompactReplay::IsCompact(const uint8_t* bytes, size_t size)
{
	return bytes != nullptr && size >= sizeof(OuterHeader) &&
		memcmp(bytes, kMagic, sizeof(kMagic)) == 0;
}

bool CompactReplay::PackFromPayload(const uint8_t* payload, size_t payloadSize, uint16_t recordVersion,
	std::vector<uint8_t>& outCompact, std::string* outError)
{
	outCompact.clear();

	if (payload == nullptr || payloadSize < kPayloadHeaderBytes + sizeof(uint32_t))
	{
		SetError(outError, "replay payload is too small");
		return false;
	}

	if (memcmp(payload, kPayloadMagic, 14) != 0)
	{
		SetError(outError, "replay payload magic mismatch");
		return false;
	}

	const uint32_t payloadMagicVersion = ReadU32(payload + 0x10);
	const uint32_t matchMode = ReadU32(payload + 0x28);
	const uint32_t roundsToWin = ReadU32(payload + 0x34);
	const uint32_t roundTimer = ReadU32(payload + 0x38);
	const uint32_t ruleA = ReadU32(payload + 0x3C);
	const uint32_t ruleB = ReadU32(payload + 0x40);
	const uint32_t side0 = ReadU32(payload + 0x44);
	const uint32_t chara0 = ReadU32(payload + 0x48);
	const uint32_t side1 = ReadU32(payload + 0x90);
	const uint32_t chara1 = ReadU32(payload + 0x94);
	const uint32_t roundCount = ReadU32(payload + kPayloadHeaderBytes);

	if (roundCount == 0 || roundCount > kMaxRounds || chara0 > 255u || chara1 > 255u)
	{
		SetError(outError, "replay header values out of compact range");
		return false;
	}

	std::vector<uint8_t> inner;
	inner.reserve(2048);

	AppendU32(inner, payloadMagicVersion);
	AppendVarU32(inner, matchMode);
	AppendVarU32(inner, roundsToWin);
	AppendVarU32(inner, roundTimer);
	AppendVarU32(inner, ruleA);
	AppendVarU32(inner, ruleB);
	AppendVarU32(inner, side0);
	AppendVarU32(inner, side1);

	std::vector<uint8_t> durations;
	std::vector<uint8_t> inputs;
	durations.reserve(2048);
	inputs.reserve(2048);

	size_t pos = kPayloadHeaderBytes + sizeof(uint32_t);

	for (uint32_t r = 0; r < roundCount; ++r)
	{
		if (pos + kRoundHeaderBytes > payloadSize)
		{
			SetError(outError, "replay payload truncated inside round header");
			return false;
		}

		uint8_t rngCount = 0;
		for (size_t i = 0; i < kRoundRngDwords; ++i)
		{
			if (ReadU32(payload + pos + i * sizeof(uint32_t)) != 0)
				rngCount = static_cast<uint8_t>(i + 1);
		}

		AppendU8(inner, rngCount);
		for (uint8_t i = 0; i < rngCount; ++i)
			AppendU32(inner, ReadU32(payload + pos + static_cast<size_t>(i) * sizeof(uint32_t)));

		for (size_t i = 0; i < 3; ++i)
			AppendVarU32(inner, ReadU32(payload + pos + kRoundRngBytes + i * sizeof(uint32_t)));

		pos += kRoundHeaderBytes;

		for (size_t track = 0; track < kRoundTrackCount; ++track)
		{
			if (pos + sizeof(uint32_t) > payloadSize)
			{
				SetError(outError, "replay payload truncated inside track count");
				return false;
			}

			const uint32_t count = ReadU32(payload + pos);
			pos += sizeof(uint32_t);

			const size_t trackBytes = static_cast<size_t>(count) * 2u;
			if (count > kMaxTrackEntries || pos + trackBytes > payloadSize)
			{
				SetError(outError, "replay payload track length out of bounds");
				return false;
			}

			if (track < 2)
			{
				AppendU16(inner, static_cast<uint16_t>(count));
				for (uint32_t k = 0; k < count; ++k)
				{
					durations.push_back(payload[pos + k * 2u]);
					inputs.push_back(payload[pos + k * 2u + 1u]);
				}
			}
			else if (count != 0)
			{
				SetError(outError, "replay contains unsupported auxiliary input track");
				return false;
			}

			pos += trackBytes;
		}

		if (pos + kRoundPostBytes + kRoundTailBytes > payloadSize)
		{
			SetError(outError, "replay payload truncated inside round tail");
			return false;
		}

		pos += kRoundPostBytes;

		std::vector<std::pair<uint16_t, uint32_t>> sparse;
		for (uint16_t dw = 0; dw < static_cast<uint16_t>(kRoundTailDwords); ++dw)
		{
			const uint32_t value = ReadU32(payload + pos + static_cast<size_t>(dw) * sizeof(uint32_t));
			if (value != ExpectedTailDefault(dw))
				sparse.push_back({ dw, value });
		}

		AppendU16(inner, static_cast<uint16_t>(sparse.size()));
		for (const auto& entry : sparse)
		{
			AppendU16(inner, entry.first);
			AppendU32(inner, entry.second);
		}

		pos += kRoundTailBytes;
	}

	if (pos != payloadSize)
	{
		SetError(outError, "unexpected trailing bytes in replay payload");
		return false;
	}

	PackDurationsNibbles(durations, inner);
	inner.insert(inner.end(), inputs.begin(), inputs.end());

	std::vector<uint8_t> compressed;
	const bool deflated = Deflate::Compress(inner.data(), inner.size(), compressed) &&
		compressed.size() < inner.size();
	const std::vector<uint8_t>& body = deflated ? compressed : inner;

	OuterHeader header = {};
	memcpy(header.magic, kMagic, sizeof(kMagic));
	header.formatVersion = kFormatVersion;
	header.flags = deflated ? kFlagDeflated : 0u;
	header.roundCount = static_cast<uint8_t>(roundCount);
	header.reserved = 0;
	header.recordVersion = recordVersion;
	header.chara[0] = static_cast<uint8_t>(chara0);
	header.chara[1] = static_cast<uint8_t>(chara1);
	header.innerCrc32 = Deflate::Crc32(inner.data(), inner.size());

	outCompact.resize(sizeof(header) + body.size());
	memcpy(outCompact.data(), &header, sizeof(header));
	memcpy(outCompact.data() + sizeof(header), body.data(), body.size());
	return true;
}

bool CompactReplay::PackFromRecord(const uint8_t* record, size_t recordSize,
	std::vector<uint8_t>& outCompact, std::string* outError)
{
	if (record == nullptr || recordSize != ReplayRecord::kSize)
	{
		SetError(outError, "replay record size mismatch");
		return false;
	}

	const uint32_t payloadSize = ReadU32(record + ReplayRecord::kOffPayloadSize);
	if (payloadSize == 0 || payloadSize > ReplayRecord::kMaxPayload)
	{
		SetError(outError, "replay record payload length invalid");
		return false;
	}

	const uint16_t recordVersion = ReadU16(record + ReplayRecord::kOffVersion);
	return PackFromPayload(record + ReplayRecord::kOffPayload, payloadSize, recordVersion, outCompact, outError);
}

bool CompactReplay::UnpackToPayload(const uint8_t* compact, size_t compactSize, const UnpackOptions& options,
	std::vector<uint8_t>& outPayload, uint16_t* outRecordVersion, std::string* outError)
{
	outPayload.clear();

	OuterHeader header = {};
	std::vector<uint8_t> inner;
	if (!DecodeInner(compact, compactSize, header, inner, outError))
		return false;

	Reader reader(inner.data(), inner.size());

	uint32_t payloadMagicVersion = 0;
	uint32_t matchMode = 0;
	uint32_t roundsToWin = 0;
	uint32_t roundTimer = 0;
	uint32_t ruleA = 0;
	uint32_t ruleB = 0;
	uint32_t side0 = 0;
	uint32_t side1 = 0;

	if (!reader.ReadU32(payloadMagicVersion) ||
		!reader.ReadVarU32(matchMode) ||
		!reader.ReadVarU32(roundsToWin) ||
		!reader.ReadVarU32(roundTimer) ||
		!reader.ReadVarU32(ruleA) ||
		!reader.ReadVarU32(ruleB) ||
		!reader.ReadVarU32(side0) ||
		!reader.ReadVarU32(side1))
	{
		SetError(outError, "compact replay match header truncated");
		return false;
	}

	std::vector<RoundMeta> rounds(header.roundCount);
	size_t totalEvents = 0;

	for (uint8_t r = 0; r < header.roundCount; ++r)
	{
		RoundMeta& meta = rounds[r];

		if (!reader.ReadU8(meta.rngCount) || meta.rngCount > kRoundRngDwords)
		{
			SetError(outError, "compact replay round rng header invalid");
			return false;
		}

		for (uint8_t i = 0; i < meta.rngCount; ++i)
		{
			if (!reader.ReadU32(meta.rng[i]))
			{
				SetError(outError, "compact replay round rng truncated");
				return false;
			}
		}

		for (size_t i = 0; i < 3; ++i)
		{
			if (!reader.ReadVarU32(meta.roundFlags[i]))
			{
				SetError(outError, "compact replay round flags truncated");
				return false;
			}
		}

		if (!reader.ReadU16(meta.trackCount[0]) || !reader.ReadU16(meta.trackCount[1]))
		{
			SetError(outError, "compact replay track counts truncated");
			return false;
		}

		totalEvents += static_cast<size_t>(meta.trackCount[0]) + static_cast<size_t>(meta.trackCount[1]);

		uint16_t sparseCount = 0;
		if (!reader.ReadU16(sparseCount) || sparseCount > kRoundTailDwords)
		{
			SetError(outError, "compact replay sparse tail header invalid");
			return false;
		}

		meta.sparseTail.resize(sparseCount);
		for (uint16_t i = 0; i < sparseCount; ++i)
		{
			if (!reader.ReadU16(meta.sparseTail[i].first) ||
				!reader.ReadU32(meta.sparseTail[i].second) ||
				meta.sparseTail[i].first >= kRoundTailDwords)
			{
				SetError(outError, "compact replay sparse tail entry invalid");
				return false;
			}
		}
	}

	std::vector<uint8_t> durations;
	if (!UnpackDurationsNibbles(reader, totalEvents, durations))
	{
		SetError(outError, "compact replay duration stream truncated");
		return false;
	}

	const uint8_t* const inputs = reader.Consume(totalEvents);

	if (inputs == nullptr || reader.Remaining() != 0)
	{
		SetError(outError, "compact replay input stream size mismatch");
		return false;
	}

	const size_t totalPayloadBytes = kPayloadHeaderBytes + sizeof(uint32_t) +
		static_cast<size_t>(header.roundCount) * (kRoundHeaderBytes + kRoundTrackCount * sizeof(uint32_t) +
			kRoundPostBytes + kRoundTailBytes) +
		totalEvents * 2u;

	if (totalPayloadBytes > ReplayRecord::kMaxPayload)
	{
		SetError(outError, "reconstructed replay exceeds game payload limit");
		return false;
	}

	outPayload.assign(totalPayloadBytes, 0);
	uint8_t* const dst = outPayload.data();

	memcpy(dst, kPayloadMagic, sizeof(kPayloadMagic));
	WriteU32(dst + 0x10, payloadMagicVersion);
	WriteU32(dst + 0x28, matchMode);
	WriteU32(dst + 0x2C, options.stage);
	WriteU32(dst + 0x30, options.bgm);
	WriteU32(dst + 0x34, roundsToWin);
	WriteU32(dst + 0x38, roundTimer);
	WriteU32(dst + 0x3C, ruleA);
	WriteU32(dst + 0x40, ruleB);

	WriteU32(dst + 0x44, side0);
	WriteU32(dst + 0x48, header.chara[0]);
	WriteU32(dst + 0x4C, options.color[0]);

	WriteU32(dst + 0x90, side1);
	WriteU32(dst + 0x94, header.chara[1]);
	WriteU32(dst + 0x98, options.color[1]);

	WriteU32(dst + kPayloadHeaderBytes, header.roundCount);

	size_t pos = kPayloadHeaderBytes + sizeof(uint32_t);
	size_t eventCursor = 0;

	for (uint8_t r = 0; r < header.roundCount; ++r)
	{
		const RoundMeta& meta = rounds[r];

		for (uint8_t i = 0; i < meta.rngCount; ++i)
			WriteU32(dst + pos + static_cast<size_t>(i) * sizeof(uint32_t), meta.rng[i]);

		for (size_t i = 0; i < 3; ++i)
			WriteU32(dst + pos + kRoundRngBytes + i * sizeof(uint32_t), meta.roundFlags[i]);

		pos += kRoundHeaderBytes;

		for (size_t track = 0; track < kRoundTrackCount; ++track)
		{
			const uint32_t count = track < 2 ? meta.trackCount[track] : 0u;
			WriteU32(dst + pos, count);
			pos += sizeof(uint32_t);

			for (uint32_t k = 0; k < count; ++k)
			{
				dst[pos + k * 2u] = durations[eventCursor];
				dst[pos + k * 2u + 1u] = inputs[eventCursor];
				++eventCursor;
			}
			pos += static_cast<size_t>(count) * 2u;
		}

		WriteU32(dst + pos, kRoundPostSizeMarker);
		WriteU32(dst + pos + sizeof(uint32_t), 0u);
		pos += kRoundPostBytes;

		for (const FixedTailMarker& marker : kFixedTailMarkers)
			WriteU32(dst + pos + static_cast<size_t>(marker.dwordIndex) * sizeof(uint32_t), marker.value);

		for (const auto& entry : meta.sparseTail)
			WriteU32(dst + pos + static_cast<size_t>(entry.first) * sizeof(uint32_t), entry.second);

		pos += kRoundTailBytes;
	}

	if (outRecordVersion != nullptr)
		*outRecordVersion = header.recordVersion;

	return true;
}

bool CompactReplay::UnpackToRecord(const uint8_t* compact, size_t compactSize, const UnpackOptions& options,
	std::vector<uint8_t>& outRecord, std::string* outError)
{
	std::vector<uint8_t> payload;
	uint16_t recordVersion = 0;

	if (!UnpackToPayload(compact, compactSize, options, payload, &recordVersion, outError))
		return false;

	OuterHeader header = {};
	memcpy(&header, compact, sizeof(header));

	ReplayRecord::Facts facts = {};
	facts.version = recordVersion;
	facts.time = DefaultTimestamp(options.time);
	facts.author = options.author;
	facts.winner = options.winner;
	facts.player[0] = { options.steamId[0], static_cast<int>(header.chara[0]) };
	facts.player[1] = { options.steamId[1], static_cast<int>(header.chara[1]) };

	if (!ReplayRecord::FromPayload(payload, facts, outRecord))
	{
		SetError(outError, "could not assemble replay record");
		return false;
	}

	return true;
}

bool CompactReplay::Inspect(const uint8_t* compact, size_t compactSize, Info& outInfo, std::string* outError)
{
	outInfo = Info();

	OuterHeader header = {};
	std::vector<uint8_t> inner;
	if (!DecodeInner(compact, compactSize, header, inner, outError))
		return false;

	Reader reader(inner.data(), inner.size());

	uint32_t skipField = 0;
	if (!reader.ReadU32(skipField))
	{
		SetError(outError, "compact replay match header truncated");
		return false;
	}

	for (int i = 0; i < 7; ++i)
	{
		if (!reader.ReadVarU32(skipField))
		{
			SetError(outError, "compact replay match header truncated");
			return false;
		}
	}

	std::vector<uint16_t> counts[2];
	counts[0].resize(header.roundCount);
	counts[1].resize(header.roundCount);

	size_t totalEvents = 0;
	uint32_t eventsPerSide[2] = { 0, 0 };

	for (uint8_t r = 0; r < header.roundCount; ++r)
	{
		uint8_t rngCount = 0;
		if (!reader.ReadU8(rngCount) || rngCount > kRoundRngDwords ||
			reader.Consume(static_cast<size_t>(rngCount) * sizeof(uint32_t)) == nullptr)
		{
			SetError(outError, "compact replay round rng invalid");
			return false;
		}

		for (size_t i = 0; i < 3; ++i)
		{
			uint32_t dummy = 0;
			if (!reader.ReadVarU32(dummy))
			{
				SetError(outError, "compact replay round flags truncated");
				return false;
			}
		}

		if (!reader.ReadU16(counts[0][r]) || !reader.ReadU16(counts[1][r]))
		{
			SetError(outError, "compact replay track counts truncated");
			return false;
		}

		eventsPerSide[0] += counts[0][r];
		eventsPerSide[1] += counts[1][r];
		totalEvents += static_cast<size_t>(counts[0][r]) + static_cast<size_t>(counts[1][r]);

		uint16_t sparseCount = 0;
		if (!reader.ReadU16(sparseCount) || sparseCount > kRoundTailDwords ||
			reader.Consume(static_cast<size_t>(sparseCount) * 6u) == nullptr)
		{
			SetError(outError, "compact replay sparse tail invalid");
			return false;
		}
	}

	std::vector<uint8_t> durations;
	if (!UnpackDurationsNibbles(reader, totalEvents, durations) ||
		reader.Consume(totalEvents) == nullptr ||
		reader.Remaining() != 0)
	{
		SetError(outError, "compact replay input stream size mismatch");
		return false;
	}

	uint32_t totalFrames = 0;
	size_t cursor = 0;
	for (uint8_t r = 0; r < header.roundCount; ++r)
	{
		uint32_t p1Frames = 0;
		for (uint16_t k = 0; k < counts[0][r]; ++k)
			p1Frames += durations[cursor++];

		uint32_t p2Frames = 0;
		for (uint16_t k = 0; k < counts[1][r]; ++k)
			p2Frames += durations[cursor++];

		totalFrames += p1Frames >= p2Frames ? p1Frames : p2Frames;
	}

	outInfo.formatVersion = header.formatVersion;
	outInfo.recordVersion = header.recordVersion;
	outInfo.chara[0] = header.chara[0];
	outInfo.chara[1] = header.chara[1];
	outInfo.roundCount = header.roundCount;
	outInfo.totalFrames = totalFrames;
	outInfo.inputEvents[0] = eventsPerSide[0];
	outInfo.inputEvents[1] = eventsPerSide[1];
	return true;
}
