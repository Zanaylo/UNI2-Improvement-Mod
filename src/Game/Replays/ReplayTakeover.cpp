#include "Game/Replays/ReplayTakeover.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Replays/ReplayState.h"
#include "Hooks/GameHook.h"

namespace {

typedef bool(__fastcall* LoadSnapshotFn)(void* seek, void* unused, const ReplaySnapshot* snapshot);
typedef void(__fastcall* StoreCursorsFn)(ReplaySnapshot* snapshot);
typedef void(__fastcall* RestartFn)(void* assist);
typedef int(__stdcall* SerializeFn)(int mode, uint8_t* buffer, int unused);

GameHook<LoadSnapshotFn> g_loadSnapshotHook("ReplayLoadSnapshot");
ReplayTakeover::RestartPointFn g_restartPoint = nullptr;

template <typename Fn>
Fn GameFunction(uintptr_t rva)
{
	const uintptr_t address = CodeSignatures::Address(rva);

	return IsAddressInGameModule(address) ? reinterpret_cast<Fn>(address) : nullptr;
}

uint8_t* At(uintptr_t rva)
{
	return reinterpret_cast<uint8_t*>(RvaToAddress(rva));
}

bool IsSet(uintptr_t rva)
{
	uint8_t value = 0;

	return TryReadMemory(&value, At(rva), sizeof(value)) && value != 0;
}

bool IsMenuOpen()
{
	uint32_t open = 0;

	return !TryReadDword(At(GameOffsets::kBattlePauseActive), open) || open != 0;
}

bool __fastcall HookedLoadSnapshot(void* seek, void* unused, const ReplaySnapshot* snapshot)
{
	const bool restarting = reinterpret_cast<const uint8_t*>(snapshot) == At(GameOffsets::kReplayAssistSnapshot) &&
		ReplayTakeover::IsActive();
	const ReplaySnapshot* const chosen = restarting ? g_restartPoint() : nullptr;

	return g_loadSnapshotHook.Original()(seek, unused, chosen != nullptr ? chosen : snapshot);
}

}

bool ReplayTakeover::Install(RestartPointFn restartPoint)
{
	if (restartPoint == nullptr || !MemoryMap::IsSupportedVersion())
		return false;

	g_restartPoint = restartPoint;

	const bool hooked = g_loadSnapshotHook.InstallRva(GameOffsets::kFnReplayLoadSnapshot, &HookedLoadSnapshot);
	LOG("ReplayTakeover: %s", hooked ? "hooked" : "the snapshot loader is not where this game version expects it");
	return hooked;
}

bool ReplayTakeover::IsActive()
{
	return ReplayState::IsPlaying() && MemoryMap::IsSupportedVersion() &&
		IsSet(GameOffsets::kReplayAssist + GameOffsets::kReplayAssistActive);
}

TakeoverStatus ReplayTakeover::Read()
{
	TakeoverStatus status = {};

	if (!IsActive())
		return status;

	status.active = true;
	status.plus = IsSet(GameOffsets::kReplayAssist + GameOffsets::kReplayAssistPlus);
	status.standby = IsSet(GameOffsets::kReplayAssist + GameOffsets::kReplayAssistStandby) ||
		IsSet(GameOffsets::kReplayAssist + GameOffsets::kReplayAssistNeedsLoad);
	status.menuOpen = IsMenuOpen();
	return status;
}

bool ReplayTakeover::Capture(ReplaySnapshot& out)
{
	const SerializeFn serialize = GameFunction<SerializeFn>(GameOffsets::kFnSerializeBattleState);
	const StoreCursorsFn storeCursors = GameFunction<StoreCursorsFn>(GameOffsets::kFnReplayStoreCursors);

	if (serialize == nullptr || storeCursors == nullptr)
		return false;

	uint8_t* const buffer = At(GameOffsets::kReplaySeek + GameOffsets::kReplaySeekBuffer);
	uint8_t* const copying = At(GameOffsets::kReplaySeek + GameOffsets::kReplaySeekCopying);

	out = {};
	// The seek step has already counted this frame; the game takes it back the same way when it pauses.
	out.frame = *reinterpret_cast<const int32_t*>(At(GameOffsets::kReplaySeek + GameOffsets::kReplaySeekFrame)) - 1;
	out.data = buffer;

	*copying = 1;
	out.size = serialize(0, buffer, 0);
	*copying = 0;

	storeCursors(&out);
	return out.size > 0;
}

bool ReplayTakeover::Restart()
{
	const RestartFn restart = GameFunction<RestartFn>(GameOffsets::kFnReplayAssistRestart);

	if (restart == nullptr)
		return false;

	restart(At(GameOffsets::kReplayAssist));
	return true;
}
