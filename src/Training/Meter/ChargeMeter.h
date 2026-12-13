#pragma once

#include <cstdint>

namespace ChargeMeter
{
	constexpr int kRingCapacity = 120;
	constexpr int kMaxSegments = 5;
	constexpr int kMaxPartitions = 4;
	constexpr int kMaxPartitionGap = 10;
	constexpr int kMaxSlots = 7;
	constexpr int kMaxTiers = 5;

	constexpr int kCharaWaldstein = 2;
	constexpr int kCharaVatista = 7;
	constexpr int kCharaHilda = 10;
	constexpr int kCharaKuon = 23;

	enum Direction : uint8_t
	{
		Dir_Back = 0,
		Dir_Down,
		Dir_Forward,
		Dir_Up,
		Dir_ButtonA,
		Dir_ButtonB,
		Dir_ButtonC
	};

	inline bool IsButtonDirection(Direction direction)
	{
		return direction >= Dir_ButtonA;
	}

	struct KeyEntry
	{
		int32_t frames;
		uint32_t held;
		uint16_t buttonHold[4];
	};

	struct KeyRing
	{
		KeyEntry entries[kRingCapacity];
		int head;
	};

	struct MoveSpec
	{
		Direction direction;
		int chargeParam;
		int secondaryParam;
		int groundGrace;
		int airGrace;
		bool allowPartition;
		int tierCount;
		int tierParams[kMaxTiers];
	};

	struct EngineCheck
	{
		bool ready;
		bool partitioned;
		bool rejectedByOvercharge;
	};

	struct SlotState
	{
		Direction direction;
		int requiredFrames;
		int secondaryRequiredFrames;
		int graceFrames;
		bool allowPartition;

		bool holding;
		int leadingGap;

		int segmentCount;
		int segments[kMaxSegments];
		int gapAfter[kMaxSegments];
		int totalFrames;
		int partitionCount;

		bool ready;
		bool secondaryReady;
		bool readyPartitioned;
		bool overcharged;

		int graceRemaining;
		int graceTotal;

		bool inPartitionGap;
		int partitionGapRemaining;

		int tierLevel;
		int tierCount;
		int tierStartFrames;
		int tierTargetFrames;
	};

	uint32_t DirectionMask(Direction direction, bool facingLeft);

	bool GetCharacterSpecs(int charaId, const MoveSpec*& outSpecs, int& outCount);

	EngineCheck CheckReady(const KeyRing& ring, Direction direction, bool facingLeft,
		int chargeParam, int graceFrames, bool allowPartition);

	SlotState EvaluateSlot(const KeyRing& ring, const MoveSpec& spec, bool facingLeft, bool airborne);
}
