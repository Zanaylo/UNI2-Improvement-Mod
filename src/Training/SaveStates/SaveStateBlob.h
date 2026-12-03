#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace SaveStateBlob
{
	constexpr uint32_t kMagic = 0x54533255u;
	constexpr uint32_t kFormatVersion = 5;
	constexpr int kAssetAnchorCount = 15;
	constexpr uint32_t kFlagUnresolvedHeapPointer = 1u << 0;

	enum class RelocKind : uint32_t
	{
		GameRva = 1,
		AssetAnchor = 2,
		PatternPtr = 3,
		FramePtr = 4,
		FrameExtraPtr = 5,
		GameRvaLe = 6,
	};

	struct Relocation
	{
		uint32_t blobOffset;
		uint32_t kind;
		uint32_t target;
		uint32_t indexA;
		uint32_t indexB;
	};

	struct Anchors
	{
		uint32_t ptrs[kAssetAnchorCount];
	};

	struct BankResolver
	{
		uint32_t (*resolvePattern)(uint32_t bankPtr, uint32_t patternIndex);
		uint32_t (*resolveFrame)(uint32_t bankPtr, uint32_t patternIndex, uint32_t frameIndex);
		uint32_t (*resolveFrameExtra)(uint32_t bankPtr, uint32_t patternIndex, uint32_t frameIndex);
	};

	struct Header
	{
		uint32_t buildStamp;
		int32_t p1Chara;
		int32_t p2Chara;
		uint32_t flags;
		uint32_t dataSize;
		uint32_t relocCount;
	};

	struct Snapshot
	{
		uint32_t buildStamp = 0;
		int32_t p1Chara = -1;
		int32_t p2Chara = -1;
		uint32_t flags = 0;
		std::vector<uint8_t> data;
		std::vector<Relocation> relocations;
	};

	uint32_t ReadBe32(const uint8_t* bytes);
	void WriteBe32(uint8_t* bytes, uint32_t value);
	uint32_t ReadLe32(const uint8_t* bytes);
	void WriteLe32(uint8_t* bytes, uint32_t value);

	bool SerializeFile(const Snapshot& snapshot, std::vector<uint8_t>& outBytes);
	bool DeserializeFile(const uint8_t* bytes, size_t size, Snapshot& outSnapshot);
	bool PeekHeader(const uint8_t* bytes, size_t size, Header& outHeader);

	bool Relocate(const Snapshot& snapshot, uintptr_t currentGameBase, const Anchors& currentAnchors,
		const BankResolver& resolver, std::vector<uint8_t>& outBuffer,
		char* errorBuffer = nullptr, size_t errorSize = 0);
}
