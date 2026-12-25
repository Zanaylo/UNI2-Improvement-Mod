#pragma once

#include "Game/Engine/GameOffsets.h"
#include "Training/SaveStates/RecordingPlan.h"

#include <cstdint>

struct RecordingState
{
	static constexpr int kPlayers = 2;

	bool valid = false;
	RecordingPlan::Playback playback;
	uint32_t phase = 0;
	uint8_t recorder[GameOffsets::kRecorderTake] = {};
	uint8_t queues[kPlayers][GameOffsets::kPadRecordStride] = {};
};

struct DummyInputState
{
	static constexpr int kKeyRingEntries = 120;

	RecordingState recording;
	bool valid = false;
	uint8_t hold = 0;
	int32_t ringHead = 0;
	int32_t ringCount = 0;
	uint8_t inputs[GameOffsets::kPlayerDataInputBytes] = {};
	uint8_t ring[kKeyRingEntries * GameOffsets::kPlayerDataVectorStride] = {};
};

namespace RecordingStates
{
	void CaptureDummy(DummyInputState& out);
	void RewindDummy(const DummyInputState& atStart);
	RecordingState Capture();
	void Restore(const RecordingState& saved);
}
