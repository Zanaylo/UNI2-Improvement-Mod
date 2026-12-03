#include "Training/SaveStates/SaveStateBlob.h"

#include <cstdio>
#include <cstring>

namespace {

constexpr uint32_t kMinValidPointer = 0x10000u;
constexpr uint32_t kMaxDataBytes = 0x100000u;
constexpr uint32_t kMaxRelocations = 65536u;

struct DiskHeader
{
	uint32_t magic;
	uint32_t version;
	uint32_t buildStamp;
	int32_t p1Chara;
	int32_t p2Chara;
	uint32_t flags;
	uint32_t dataSize;
	uint32_t relocCount;
	uint32_t crc32;
};

static_assert(sizeof(DiskHeader) == 36, "SaveStateBlob disk header must stay 36 bytes");
static_assert(sizeof(SaveStateBlob::Relocation) == 20, "SaveStateBlob relocation must stay 20 bytes");

struct CrcTable
{
	uint32_t entries[256];

	CrcTable()
	{
		for (uint32_t i = 0; i < 256; ++i)
		{
			uint32_t c = i;
			for (int bit = 0; bit < 8; ++bit)
				c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
			entries[i] = c;
		}
	}
};

uint32_t ComputeCrc32(const uint8_t* data, size_t size, uint32_t seed = 0xffffffffu)
{
	static const CrcTable kTable;
	uint32_t crc = seed;

	for (size_t i = 0; i < size; ++i)
		crc = (crc >> 8) ^ kTable.entries[(crc ^ data[i]) & 0xffu];

	return crc;
}

uint32_t FinalizeCrc32(uint32_t crc)
{
	return ~crc;
}

void WriteError(char* buffer, size_t size, const char* message)
{
	if (buffer != nullptr && size > 0)
		strncpy_s(buffer, size, message, _TRUNCATE);
}

bool ValidateHeader(const DiskHeader& header)
{
	return header.magic == SaveStateBlob::kMagic &&
		header.version == SaveStateBlob::kFormatVersion &&
		header.dataSize > 0 &&
		header.dataSize <= kMaxDataBytes &&
		header.relocCount <= kMaxRelocations;
}

bool ResolveBankPointer(const SaveStateBlob::Relocation& reloc, const SaveStateBlob::Anchors& anchors,
	const SaveStateBlob::BankResolver& resolver, uint32_t& outPtr, char* errorBuffer, size_t errorSize)
{
	if (reloc.target >= SaveStateBlob::kAssetAnchorCount)
	{
		WriteError(errorBuffer, errorSize, "asset anchor index out of range");
		return false;
	}

	const uint32_t bankPtr = anchors.ptrs[reloc.target];

	if (bankPtr < kMinValidPointer)
	{
		if (errorBuffer != nullptr && errorSize > 0)
			sprintf_s(errorBuffer, errorSize, "asset anchor %u is null in this session", reloc.target);
		return false;
	}

	const auto kind = static_cast<SaveStateBlob::RelocKind>(reloc.kind);

	if (kind == SaveStateBlob::RelocKind::AssetAnchor)
	{
		outPtr = bankPtr;
		return true;
	}

	if (kind == SaveStateBlob::RelocKind::PatternPtr)
	{
		outPtr = resolver.resolvePattern != nullptr ? resolver.resolvePattern(bankPtr, reloc.indexA) : 0;
		if (outPtr < kMinValidPointer)
		{
			if (errorBuffer != nullptr && errorSize > 0)
				sprintf_s(errorBuffer, errorSize, "pattern %u not found in anchor %u", reloc.indexA, reloc.target);
			return false;
		}
		return true;
	}

	if (kind == SaveStateBlob::RelocKind::FramePtr)
	{
		outPtr = resolver.resolveFrame != nullptr
			? resolver.resolveFrame(bankPtr, reloc.indexA, reloc.indexB) : 0;
		if (outPtr < kMinValidPointer)
		{
			if (errorBuffer != nullptr && errorSize > 0)
			{
				sprintf_s(errorBuffer, errorSize, "frame %u/%u not found in anchor %u",
					reloc.indexA, reloc.indexB, reloc.target);
			}
			return false;
		}
		return true;
	}

	if (kind == SaveStateBlob::RelocKind::FrameExtraPtr)
	{
		outPtr = resolver.resolveFrameExtra != nullptr
			? resolver.resolveFrameExtra(bankPtr, reloc.indexA, reloc.indexB) : 0;
		if (outPtr < kMinValidPointer)
		{
			if (errorBuffer != nullptr && errorSize > 0)
			{
				sprintf_s(errorBuffer, errorSize, "frame extra %u/%u not found in anchor %u",
					reloc.indexA, reloc.indexB, reloc.target);
			}
			return false;
		}
		return true;
	}

	WriteError(errorBuffer, errorSize, "unknown relocation kind");
	return false;
}

}

uint32_t SaveStateBlob::ReadBe32(const uint8_t* bytes)
{
	return (static_cast<uint32_t>(bytes[0]) << 24) |
		(static_cast<uint32_t>(bytes[1]) << 16) |
		(static_cast<uint32_t>(bytes[2]) << 8) |
		static_cast<uint32_t>(bytes[3]);
}

void SaveStateBlob::WriteBe32(uint8_t* bytes, uint32_t value)
{
	bytes[0] = static_cast<uint8_t>((value >> 24) & 0xffu);
	bytes[1] = static_cast<uint8_t>((value >> 16) & 0xffu);
	bytes[2] = static_cast<uint8_t>((value >> 8) & 0xffu);
	bytes[3] = static_cast<uint8_t>(value & 0xffu);
}

uint32_t SaveStateBlob::ReadLe32(const uint8_t* bytes)
{
	return static_cast<uint32_t>(bytes[0]) |
		(static_cast<uint32_t>(bytes[1]) << 8) |
		(static_cast<uint32_t>(bytes[2]) << 16) |
		(static_cast<uint32_t>(bytes[3]) << 24);
}

void SaveStateBlob::WriteLe32(uint8_t* bytes, uint32_t value)
{
	bytes[0] = static_cast<uint8_t>(value & 0xffu);
	bytes[1] = static_cast<uint8_t>((value >> 8) & 0xffu);
	bytes[2] = static_cast<uint8_t>((value >> 16) & 0xffu);
	bytes[3] = static_cast<uint8_t>((value >> 24) & 0xffu);
}

bool SaveStateBlob::SerializeFile(const Snapshot& snapshot, std::vector<uint8_t>& outBytes)
{
	if (snapshot.data.empty() || snapshot.data.size() > kMaxDataBytes ||
		snapshot.relocations.size() > kMaxRelocations)
	{
		return false;
	}

	const size_t relocBytes = snapshot.relocations.size() * sizeof(Relocation);
	const size_t totalBytes = sizeof(DiskHeader) + relocBytes + snapshot.data.size();

	DiskHeader header = {};
	header.magic = kMagic;
	header.version = kFormatVersion;
	header.buildStamp = snapshot.buildStamp;
	header.p1Chara = snapshot.p1Chara;
	header.p2Chara = snapshot.p2Chara;
	header.flags = snapshot.flags;
	header.dataSize = static_cast<uint32_t>(snapshot.data.size());
	header.relocCount = static_cast<uint32_t>(snapshot.relocations.size());

	uint32_t crc = 0xffffffffu;

	if (relocBytes > 0)
		crc = ComputeCrc32(reinterpret_cast<const uint8_t*>(snapshot.relocations.data()), relocBytes, crc);

	crc = ComputeCrc32(snapshot.data.data(), snapshot.data.size(), crc);
	header.crc32 = FinalizeCrc32(crc);

	outBytes.resize(totalBytes);
	memcpy(outBytes.data(), &header, sizeof(header));

	if (relocBytes > 0)
		memcpy(outBytes.data() + sizeof(header), snapshot.relocations.data(), relocBytes);

	memcpy(outBytes.data() + sizeof(header) + relocBytes, snapshot.data.data(), snapshot.data.size());
	return true;
}

bool SaveStateBlob::PeekHeader(const uint8_t* bytes, size_t size, Header& outHeader)
{
	if (bytes == nullptr || size < sizeof(DiskHeader))
		return false;

	DiskHeader raw = {};
	memcpy(&raw, bytes, sizeof(raw));

	if (!ValidateHeader(raw))
		return false;

	outHeader.buildStamp = raw.buildStamp;
	outHeader.p1Chara = raw.p1Chara;
	outHeader.p2Chara = raw.p2Chara;
	outHeader.flags = raw.flags;
	outHeader.dataSize = raw.dataSize;
	outHeader.relocCount = raw.relocCount;
	return true;
}

bool SaveStateBlob::DeserializeFile(const uint8_t* bytes, size_t size, Snapshot& outSnapshot)
{
	if (bytes == nullptr || size < sizeof(DiskHeader))
		return false;

	DiskHeader header = {};
	memcpy(&header, bytes, sizeof(header));

	if (!ValidateHeader(header))
		return false;

	const size_t relocBytes = static_cast<size_t>(header.relocCount) * sizeof(Relocation);
	const size_t expectedSize = sizeof(DiskHeader) + relocBytes + header.dataSize;

	if (size != expectedSize)
		return false;

	const uint8_t* const payload = bytes + sizeof(DiskHeader);
	const uint32_t actualCrc = FinalizeCrc32(ComputeCrc32(payload, relocBytes + header.dataSize));

	if (actualCrc != header.crc32)
		return false;

	outSnapshot.buildStamp = header.buildStamp;
	outSnapshot.p1Chara = header.p1Chara;
	outSnapshot.p2Chara = header.p2Chara;
	outSnapshot.flags = header.flags;
	outSnapshot.relocations.resize(header.relocCount);

	if (relocBytes > 0)
		memcpy(outSnapshot.relocations.data(), payload, relocBytes);

	outSnapshot.data.resize(header.dataSize);
	memcpy(outSnapshot.data.data(), payload + relocBytes, header.dataSize);
	return true;
}

bool SaveStateBlob::Relocate(const Snapshot& snapshot, uintptr_t currentGameBase,
	const Anchors& currentAnchors, const BankResolver& resolver, std::vector<uint8_t>& outBuffer,
	char* errorBuffer, size_t errorSize)
{
	if (snapshot.data.empty() || snapshot.data.size() > kMaxDataBytes)
	{
		WriteError(errorBuffer, errorSize, "snapshot payload is empty or oversized");
		return false;
	}

	if ((snapshot.flags & kFlagUnresolvedHeapPointer) != 0)
	{
		WriteError(errorBuffer, errorSize, "snapshot contains unanchored heap pointers from another session");
		return false;
	}

	if (currentGameBase < kMinValidPointer)
	{
		WriteError(errorBuffer, errorSize, "invalid game base address");
		return false;
	}

	outBuffer = snapshot.data;

	for (const Relocation& reloc : snapshot.relocations)
	{
		if (static_cast<size_t>(reloc.blobOffset) + sizeof(uint32_t) > outBuffer.size())
		{
			WriteError(errorBuffer, errorSize, "relocation offset out of range");
			return false;
		}

		if (reloc.kind == static_cast<uint32_t>(RelocKind::GameRvaLe))
		{
			WriteLe32(outBuffer.data() + reloc.blobOffset, static_cast<uint32_t>(currentGameBase + reloc.target));
			continue;
		}

		uint32_t resolved = 0;

		if (reloc.kind == static_cast<uint32_t>(RelocKind::GameRva))
		{
			resolved = static_cast<uint32_t>(currentGameBase + reloc.target);
		}
		else if (!ResolveBankPointer(reloc, currentAnchors, resolver, resolved, errorBuffer, errorSize))
		{
			return false;
		}

		WriteBe32(outBuffer.data() + reloc.blobOffset, resolved);
	}

	return true;
}
