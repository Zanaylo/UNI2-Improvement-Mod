#include "Training/Meter/ChargeMeter.h"

#include <algorithm>
#include <cstring>

namespace {

constexpr uint32_t kMaskBackRight = ((1u << 1) | (1u << 4) | (1u << 7)) << 20;
constexpr uint32_t kMaskForwardRight = ((1u << 3) | (1u << 6) | (1u << 9)) << 20;
constexpr uint32_t kMaskDown = ((1u << 1) | (1u << 2) | (1u << 3)) << 20;
constexpr uint32_t kMaskUp = ((1u << 7) | (1u << 8) | (1u << 9)) << 20;
constexpr uint32_t kMaskButtonA = 1u << 0;
constexpr uint32_t kMaskButtonB = 1u << 1;
constexpr uint32_t kMaskButtonC = 1u << 2;

constexpr int kOverchargeExtraLimit = 10;

const ChargeMeter::MoveSpec kWaldsteinSpecs[] = {
	{ ChargeMeter::Dir_Back, 37, 0, 7, 7, false, 0, {} },
};

const ChargeMeter::MoveSpec kVatistaSpecs[] = {
	{ ChargeMeter::Dir_Back, 52, 0, 10, 6, true, 0, {} },
	{ ChargeMeter::Dir_Down, 52, 37, 10, 10, true, 0, {} },
	{ ChargeMeter::Dir_Forward, 52, 0, 10, 6, true, 0, {} },
	{ ChargeMeter::Dir_Up, 42, 0, 7, 7, true, 0, {} },
	{ ChargeMeter::Dir_ButtonA, 60, 0, 7, 7, false, 0, {} },
	{ ChargeMeter::Dir_ButtonB, 60, 0, 7, 7, false, 0, {} },
	{ ChargeMeter::Dir_ButtonC, 60, 0, 7, 7, false, 0, {} },
};

const ChargeMeter::MoveSpec kHildaSpecs[] = {
	{ ChargeMeter::Dir_ButtonA, 45, 0, 7, 7, false, 5, { 45, 100, 160, 220, 480 } },
	{ ChargeMeter::Dir_ButtonB, 45, 0, 7, 7, false, 5, { 45, 110, 170, 230, 480 } },
	{ ChargeMeter::Dir_ButtonC, 45, 0, 7, 7, false, 5, { 45, 120, 180, 240, 480 } },
};

const ChargeMeter::MoveSpec kKuonSpecs[] = {
	{ ChargeMeter::Dir_Down, 52, 37, 10, 10, true, 0, {} },
};

int ButtonIndex(ChargeMeter::Direction direction)
{
	switch (direction)
	{
	case ChargeMeter::Dir_ButtonA:
		return 0;
	case ChargeMeter::Dir_ButtonB:
		return 1;
	case ChargeMeter::Dir_ButtonC:
		return 2;
	default:
		return -1;
	}
}

struct Cursor
{
	const ChargeMeter::KeyRing& ring;
	int index;
	int visited;
	int offset;
	int duration;
	bool valid;

	explicit Cursor(const ChargeMeter::KeyRing& source)
		: ring(source)
		, index(source.head)
		, visited(0)
		, offset(0)
		, duration(0)
		, valid(false)
	{
		if (index < 0 || index >= ChargeMeter::kRingCapacity)
			return;

		duration = ring.entries[index].frames;
		valid = duration > 0;
	}

	uint32_t HeldMask() const
	{
		return ring.entries[index].held;
	}

	bool Step()
	{
		if (!valid)
			return false;

		++offset;
		if (offset < duration)
			return true;

		if (visited >= ChargeMeter::kRingCapacity - 1)
		{
			valid = false;
			return false;
		}

		--index;
		if (index < 0)
			index = ChargeMeter::kRingCapacity - 1;

		++visited;
		offset = 0;
		duration = ring.entries[index].frames;
		valid = duration > 0;
		return valid;
	}
};

bool RejectsPartition(Cursor& cursor, uint32_t targetMask, int chargeParam)
{
	int extraMatch = 0;
	int phase2Gap = 0;

	while (cursor.valid)
	{
		const bool match = (cursor.HeldMask() & targetMask) != 0;
		if (!match)
		{
			int prevHeld = 0;
			while (cursor.valid)
			{
				const bool m2 = (cursor.HeldMask() & targetMask) != 0;
				if (!m2)
				{
					if (phase2Gap > ChargeMeter::kMaxPartitionGap - 1)
						return false;

					++phase2Gap;
				}
				else
				{
					++prevHeld;
					phase2Gap = 0;
				}

				if (prevHeld > chargeParam)
					return true;

				if (!cursor.Step())
					return false;
			}
			return false;
		}

		if (extraMatch > kOverchargeExtraLimit)
			return true;

		++extraMatch;
		if (!cursor.Step())
			return false;
	}

	return false;
}

void ReverseSegments(ChargeMeter::SlotState& state)
{
	const int count = state.segmentCount;
	for (int i = 0; i < count / 2; ++i)
		std::swap(state.segments[i], state.segments[count - 1 - i]);

	const int gaps = count > 1 ? count - 1 : 0;
	for (int i = 0; i < gaps / 2; ++i)
		std::swap(state.gapAfter[i], state.gapAfter[gaps - 1 - i]);
}

int EffectiveReleaseWindow(const ChargeMeter::KeyRing& ring, ChargeMeter::Direction direction,
	bool facingLeft, int chargeParam, int graceFrames, bool allowPartition, int leadingGap)
{
	if (!allowPartition)
		return graceFrames;

	if (graceFrames >= ChargeMeter::kMaxPartitionGap)
		return graceFrames;

	ChargeMeter::KeyRing probe = ring;
	const int needed = ChargeMeter::kMaxPartitionGap - leadingGap;
	if (needed <= 0)
		return ChargeMeter::kMaxPartitionGap;

	const uint32_t mask = ChargeMeter::DirectionMask(direction, facingLeft);
	int head = probe.head;
	if (head < 0 || head >= ChargeMeter::kRingCapacity)
		return graceFrames;

	if ((probe.entries[head].held & mask) == 0 && probe.entries[head].frames > 0)
	{
		probe.entries[head].frames += needed;
		const ChargeMeter::EngineCheck check = ChargeMeter::CheckReady(
			probe, direction, facingLeft, chargeParam, graceFrames, true);
		return check.ready ? ChargeMeter::kMaxPartitionGap : graceFrames;
	}

	return graceFrames;
}

}

uint32_t ChargeMeter::DirectionMask(Direction direction, bool facingLeft)
{
	switch (direction)
	{
	case Dir_Back:
		return facingLeft ? kMaskForwardRight : kMaskBackRight;
	case Dir_Forward:
		return facingLeft ? kMaskBackRight : kMaskForwardRight;
	case Dir_Down:
		return kMaskDown;
	case Dir_Up:
		return kMaskUp;
	case Dir_ButtonA:
		return kMaskButtonA;
	case Dir_ButtonB:
		return kMaskButtonB;
	case Dir_ButtonC:
		return kMaskButtonC;
	}

	return 0;
}

bool ChargeMeter::GetCharacterSpecs(int charaId, const MoveSpec*& outSpecs, int& outCount)
{
	if (charaId == kCharaWaldstein)
	{
		outSpecs = kWaldsteinSpecs;
		outCount = static_cast<int>(sizeof(kWaldsteinSpecs) / sizeof(kWaldsteinSpecs[0]));
		return true;
	}

	if (charaId == kCharaVatista)
	{
		outSpecs = kVatistaSpecs;
		outCount = static_cast<int>(sizeof(kVatistaSpecs) / sizeof(kVatistaSpecs[0]));
		return true;
	}

	if (charaId == kCharaHilda)
	{
		outSpecs = kHildaSpecs;
		outCount = static_cast<int>(sizeof(kHildaSpecs) / sizeof(kHildaSpecs[0]));
		return true;
	}

	if (charaId == kCharaKuon)
	{
		outSpecs = kKuonSpecs;
		outCount = static_cast<int>(sizeof(kKuonSpecs) / sizeof(kKuonSpecs[0]));
		return true;
	}

	outSpecs = nullptr;
	outCount = 0;
	return false;
}

ChargeMeter::EngineCheck ChargeMeter::CheckReady(const KeyRing& ring, Direction direction,
	bool facingLeft, int chargeParam, int graceFrames, bool allowPartition)
{
	const uint32_t targetMask = DirectionMask(direction, facingLeft);
	if (targetMask == 0 || chargeParam < 0)
		return { false, false, false };

	const int buttonIdx = ButtonIndex(direction);
	if (buttonIdx >= 0 && !allowPartition)
	{
		Cursor cursor(ring);
		int graceLeft = graceFrames;
		while (cursor.valid)
		{
			if ((cursor.HeldMask() & targetMask) != 0)
			{
				const int engineHold = ring.entries[cursor.index].buttonHold[buttonIdx];
				if (engineHold > 0)
					return { engineHold > chargeParam, false, false };

				break;
			}

			if (graceLeft < 1)
				return { false, false, false };

			--graceLeft;
			if (!cursor.Step())
				return { false, false, false };
		}
	}

	Cursor cursor(ring);
	int graceLeft = graceFrames;
	int heldCount = 0;
	int gapCount = 0;
	bool usedPartition = false;
	bool inGap = false;
	int partitions = 0;

	while (cursor.valid)
	{
		const bool match = (cursor.HeldMask() & targetMask) != 0;
		if (!match)
		{
			if (graceLeft < 1)
			{
				if (!allowPartition)
					return { false, false, false };

				usedPartition = true;
				if (gapCount > kMaxPartitionGap - 1)
					return { false, false, false };

				inGap = true;
				++gapCount;
			}
			else
			{
				heldCount = 0;
				++gapCount;
			}
		}
		else
		{
			if (inGap)
			{
				++partitions;
				if (partitions > kMaxPartitions)
					return { false, false, false };
			}

			++heldCount;
			inGap = false;
			gapCount = 0;
		}

		--graceLeft;

		if (heldCount > chargeParam)
		{
			if (usedPartition)
			{
				const bool stepped = cursor.Step();
				if (!stepped && cursor.visited >= kRingCapacity - 1)
					return { false, false, false };

				if (stepped && RejectsPartition(cursor, targetMask, chargeParam))
					return { false, true, true };
			}

			return { true, usedPartition, false };
		}

		if (!cursor.Step())
			return { false, false, false };
	}

	return { false, false, false };
}

ChargeMeter::SlotState ChargeMeter::EvaluateSlot(const KeyRing& ring, const MoveSpec& spec,
	bool facingLeft, bool airborne)
{
	SlotState state = {};
	state.direction = spec.direction;
	state.requiredFrames = spec.chargeParam + 1;
	state.secondaryRequiredFrames = spec.secondaryParam > 0 ? spec.secondaryParam + 1 : 0;
	state.graceFrames = airborne ? spec.airGrace : spec.groundGrace;
	state.allowPartition = spec.allowPartition;
	state.tierCount = spec.tierCount;
	if (spec.tierCount > 0)
		state.tierTargetFrames = spec.tierParams[0] + 1;

	const uint32_t targetMask = DirectionMask(spec.direction, facingLeft);
	if (targetMask == 0)
		return state;

	const int maxLeading = spec.allowPartition
		? (std::max)(state.graceFrames, kMaxPartitionGap)
		: state.graceFrames;

	Cursor cursor(ring);
	int leadingGap = 0;
	while (cursor.valid && (cursor.HeldMask() & targetMask) == 0)
	{
		++leadingGap;
		if (leadingGap > maxLeading)
			return state;

		if (!cursor.Step())
			return state;
	}

	if (!cursor.valid)
		return state;

	state.holding = (leadingGap == 0);
	state.leadingGap = leadingGap;

	const int buttonIdx = ButtonIndex(spec.direction);
	const int engineHold = (buttonIdx >= 0 && !spec.allowPartition)
		? ring.entries[cursor.index].buttonHold[buttonIdx]
		: 0;

	if (engineHold > 0)
	{
		state.segmentCount = 1;
		state.segments[0] = engineHold;
		state.totalFrames = engineHold;
	}
	else
	{
		const int maxSegs = spec.allowPartition ? kMaxSegments : 1;
		int segsRev = 0;
		int gapsRev[kMaxSegments] = {};

		while (cursor.valid && segsRev < maxSegs)
		{
			int segFrames = 0;
			while (cursor.valid && (cursor.HeldMask() & targetMask) != 0)
			{
				++segFrames;
				if (!cursor.Step())
					break;
			}

			if (segFrames == 0)
				break;

			state.segments[segsRev] = segFrames;
			state.totalFrames += segFrames;
			++segsRev;

			if (!spec.allowPartition || segsRev >= maxSegs || !cursor.valid)
				break;

			int gapFrames = 0;
			while (cursor.valid && (cursor.HeldMask() & targetMask) == 0)
			{
				++gapFrames;
				if (gapFrames > kMaxPartitionGap)
					break;

				if (!cursor.Step())
					break;
			}

			if (gapFrames > kMaxPartitionGap || !cursor.valid)
				break;

			gapsRev[segsRev - 1] = gapFrames;
		}

		state.segmentCount = segsRev;
		for (int i = 0; i < segsRev - 1; ++i)
			state.gapAfter[i] = gapsRev[i];

		ReverseSegments(state);
		state.partitionCount = state.segmentCount > 1 ? state.segmentCount - 1 : 0;
	}

	const EngineCheck primary = CheckReady(
		ring, spec.direction, facingLeft, spec.chargeParam, state.graceFrames, spec.allowPartition);

	EngineCheck secondary = { false, false, false };
	if (spec.secondaryParam > 0)
	{
		secondary = CheckReady(
			ring, spec.direction, facingLeft, spec.secondaryParam, state.graceFrames, spec.allowPartition);
	}

	state.ready = primary.ready;
	state.secondaryReady = secondary.ready;
	state.readyPartitioned = primary.partitioned || (!primary.ready && secondary.partitioned);
	state.overcharged = primary.rejectedByOvercharge || (!primary.ready && secondary.rejectedByOvercharge);

	if (!spec.allowPartition && leadingGap > 0 && !state.ready)
	{
		state.segmentCount = 0;
		state.totalFrames = 0;
		state.partitionCount = 0;
		state.leadingGap = 0;
		return state;
	}

	if (spec.tierCount > 0)
	{
		int level = 0;
		for (int i = 0; i < spec.tierCount; ++i)
		{
			if (state.totalFrames > spec.tierParams[i])
				level = i + 1;
		}

		state.tierLevel = level;
		if (level <= 0)
		{
			state.tierStartFrames = 0;
			state.tierTargetFrames = spec.tierParams[0] + 1;
		}
		else if (level < spec.tierCount)
		{
			state.tierStartFrames = spec.tierParams[level - 1] + 1;
			state.tierTargetFrames = spec.tierParams[level] + 1;
		}
		else
		{
			state.tierStartFrames = spec.tierParams[spec.tierCount - 2] + 1;
			state.tierTargetFrames = spec.tierParams[spec.tierCount - 1] + 1;
		}

		state.requiredFrames = state.tierTargetFrames;
	}

	if ((state.ready || state.secondaryReady) && leadingGap > 0)
	{
		const int activeParam = state.ready ? spec.chargeParam : spec.secondaryParam;
		const int window = EffectiveReleaseWindow(
			ring, spec.direction, facingLeft, activeParam, state.graceFrames, spec.allowPartition, leadingGap);
		state.graceTotal = window;
		state.graceRemaining = window - leadingGap + 1;
		if (state.graceRemaining < 1)
			state.graceRemaining = 1;
	}

	if (spec.allowPartition && !state.ready && leadingGap > 0 && leadingGap <= kMaxPartitionGap &&
		state.totalFrames > 0 && state.partitionCount < kMaxPartitions)
	{
		state.inPartitionGap = true;
		state.partitionGapRemaining = kMaxPartitionGap - leadingGap + 1;
	}

	return state;
}
