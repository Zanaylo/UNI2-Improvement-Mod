#include "Training/SaveStates/RecordingState.h"

#include "Core/utils.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/PlayerState.h"

#include <cstring>

namespace {

static_assert(GameOffsets::kPadRecordStride == GameOffsets::kPadRecordDepth * GameOffsets::kPadRecordBytes,
	"input delay queue layout");

uint32_t ReadGlobal(uintptr_t rva)
{
	uint32_t value = 0;
	TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), value);
	return value;
}

void* QueueOf(int player)
{
	return reinterpret_cast<void*>(RvaToAddress(GameOffsets::kPadRecordBase + player * GameOffsets::kPadRecordStride));
}

int DummySide()
{
	return ReadGlobal(GameOffsets::kPlayerSideIndex) == 0 ? 1 : 0;
}

bool IsTakeSlot(int slot)
{
	return slot >= 0 && slot < GameOffsets::kRecorderSlotCount;
}

uintptr_t TakeRva(int slot)
{
	return GameOffsets::kRecorderContainer + GameOffsets::kRecorderTakeTable + slot * GameOffsets::kRecorderTakeStride;
}

RecordingPlan::Take ReadTake(int slot)
{
	RecordingPlan::Take take;

	if (!IsTakeSlot(slot))
		return take;

	take.start = static_cast<int32_t>(ReadGlobal(TakeRva(slot) + GameOffsets::kRecorderTakeStart));
	take.bytes = static_cast<int32_t>(ReadGlobal(TakeRva(slot) + GameOffsets::kRecorderTakeLength));
	return take;
}

bool IsDummyBusy()
{
	PlayerState::State state = {};

	if (!PlayerState::Read(MemoryMap::GetCharaSlot(DummySide()), state))
		return false;

	return !state.actionable || PlayerState::IsAirborne(state);
}

RecordingPlan::Playback ReadPlayback(int slot)
{
	RecordingPlan::Playback playback;
	playback.playing = ReadGlobal(GameOffsets::kRecorderObject + GameOffsets::kRecorderMode) ==
		GameOffsets::kRecorderModePlayback;
	playback.type = static_cast<int32_t>(ReadGlobal(GameOffsets::kDummyPlaybackType));
	playback.cursor = static_cast<int32_t>(ReadGlobal(GameOffsets::kRecorderObject + GameOffsets::kRecorderCursor));
	playback.take = ReadTake(slot);
	return playback;
}

int SavedSlot(const RecordingState& saved)
{
	int32_t slot = 0;
	std::memcpy(&slot, saved.recorder + GameOffsets::kRecorderSlot, sizeof(slot));
	return slot;
}

void ClearQueue(int player)
{
	uint8_t queue[GameOffsets::kPadRecordStride] = {};
	const uint32_t neutral = GameOffsets::kPadRecordNeutral;

	for (int record = 0; record < GameOffsets::kPadRecordDepth; ++record)
	{
		uint8_t* const at = queue + record * GameOffsets::kPadRecordBytes;
		std::memcpy(at + GameOffsets::kPadRecordLever, &neutral, sizeof(neutral));
		std::memcpy(at + GameOffsets::kPadRecordRawLever, &neutral, sizeof(neutral));
	}

	TryWriteMemory(QueueOf(player), queue, sizeof(queue));
}

void RestoreQueue(int player, RecordingPlan::Queue source, const RecordingState& saved)
{
	if (source == RecordingPlan::Queue::Neutral)
	{
		ClearQueue(player);
		return;
	}

	TryWriteMemory(QueueOf(player), saved.queues[player], sizeof(saved.queues[player]));
}

void TakeFromAi(int side)
{
	uint8_t* const chara = static_cast<uint8_t*>(MemoryMap::GetCharaSlot(side));
	const uint8_t off = 0;

	if (chara != nullptr)
		TryWriteMemory(chara + GameOffsets::kPlayerDataInputHold, &off, sizeof(off));
}

void WriteRecorder(const RecordingState& saved)
{
	const uintptr_t recorder = RvaToAddress(GameOffsets::kRecorderObject);
	const uint32_t take = static_cast<uint32_t>(RvaToAddress(TakeRva(SavedSlot(saved))));

	TryWriteMemory(reinterpret_cast<void*>(recorder), saved.recorder, sizeof(saved.recorder));
	TryWriteDword(reinterpret_cast<void*>(recorder + GameOffsets::kRecorderTake), take);
	TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kDummyPlaybackPhase)), saved.phase);
}

void ResumePlayback(const RecordingState& saved)
{
	WriteRecorder(saved);

	for (int side = 0; side < RecordingState::kPlayers; ++side)
		TakeFromAi(side);
}

void* KeyRingOf(const uint8_t* chara)
{
	uint32_t begin = 0;
	uint32_t end = 0;

	if (!TryReadDword(chara + GameOffsets::kPlayerDataVectorBegin, begin) ||
		!TryReadDword(chara + GameOffsets::kPlayerDataVectorEnd, end))
	{
		return nullptr;
	}

	if (begin == 0 || end < begin || end - begin < sizeof(DummyInputState::ring))
		return nullptr;

	return reinterpret_cast<void*>(static_cast<uintptr_t>(begin));
}

}

void RecordingStates::CaptureDummy(DummyInputState& out)
{
	out.recording = Capture();
	out.valid = false;

	const uint8_t* const chara = static_cast<const uint8_t*>(MemoryMap::GetCharaSlot(DummySide()));

	if (chara == nullptr || !out.recording.valid)
		return;

	const void* const ring = KeyRingOf(chara);

	out.valid = ring != nullptr && TryReadMemory(out.ring, ring, sizeof(out.ring)) &&
		TryReadMemory(&out.hold, chara + GameOffsets::kPlayerDataInputHold, sizeof(out.hold)) &&
		TryReadMemory(&out.ringHead, chara + GameOffsets::kPlayerDataKeyBufferHead, sizeof(out.ringHead)) &&
		TryReadMemory(&out.ringCount, chara + GameOffsets::kPlayerDataKeyBufferCount, sizeof(out.ringCount)) &&
		TryReadMemory(out.inputs, chara + GameOffsets::kPlayerDataCurrentInput, sizeof(out.inputs));
}

void RecordingStates::RewindDummy(const DummyInputState& atStart)
{
	const int slot = SavedSlot(atStart.recording);

	if (!atStart.valid || !IsTakeSlot(slot) ||
		!RecordingPlan::CanRewind(atStart.recording.playback, ReadPlayback(slot)))
	{
		return;
	}

	const int side = DummySide();
	uint8_t* const chara = static_cast<uint8_t*>(MemoryMap::GetCharaSlot(side));
	void* const ring = chara != nullptr ? KeyRingOf(chara) : nullptr;

	if (ring == nullptr)
		return;

	WriteRecorder(atStart.recording);
	RestoreQueue(side, RecordingPlan::Queue::Saved, atStart.recording);

	TryWriteMemory(ring, atStart.ring, sizeof(atStart.ring));
	TryWriteMemory(chara + GameOffsets::kPlayerDataInputHold, &atStart.hold, sizeof(atStart.hold));
	TryWriteMemory(chara + GameOffsets::kPlayerDataKeyBufferHead, &atStart.ringHead, sizeof(atStart.ringHead));
	TryWriteMemory(chara + GameOffsets::kPlayerDataKeyBufferCount, &atStart.ringCount, sizeof(atStart.ringCount));
	TryWriteMemory(chara + GameOffsets::kPlayerDataCurrentInput, atStart.inputs, sizeof(atStart.inputs));
}

RecordingState RecordingStates::Capture()
{
	RecordingState state;
	state.valid = TryReadMemory(state.recorder,
		reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRecorderObject)), sizeof(state.recorder)) &&
		TryReadMemory(state.queues, QueueOf(0), sizeof(state.queues));
	state.phase = ReadGlobal(GameOffsets::kDummyPlaybackPhase);
	state.playback = ReadPlayback(SavedSlot(state));
	state.playback.dummyBusy = IsDummyBusy();
	return state;
}

void RecordingStates::Restore(const RecordingState& saved)
{
	const RecordingPlan::Playback* const playback = saved.valid ? &saved.playback : nullptr;
	const RecordingPlan::Plan plan = RecordingPlan::Decide(playback, ReadPlayback(SavedSlot(saved)));
	const int dummy = DummySide();

	RestoreQueue(dummy, plan.dummy, saved);
	RestoreQueue(1 - dummy, plan.player, saved);

	if (plan.resume)
		ResumePlayback(saved);
}
