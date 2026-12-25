#include "Network/StandbyRecovery.h"

#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"
#include "Network/NetLog.h"
#include "Network/StandbyRecoveryRule.h"

#include <Windows.h>

#include <cstdint>

namespace {

using AbortStandby_t = void(__stdcall*)(uint32_t);
using RestartStandby_t = void(__stdcall*)(uint8_t);
using PollStandbyStop_t = uint32_t(__cdecl*)();

GameHook<AbortStandby_t> g_abortHook("AbortTrainingStandby");
GameHook<PollStandbyStop_t> g_pollStopHook("PollTrainingStandbyStop");

bool g_installed = false;
volatile LONG g_enabled = 0;
volatile LONG g_recoveredCount = 0;
volatile LONG g_passThroughCount = 0;
volatile LONG g_lastDialogId = 0;

StandbyRecoveryRule::Tracker g_tracker;

template <typename T>
bool ReadGame(uintptr_t rva, T& out)
{
	const uintptr_t addr = RvaToAddress(rva);
	return IsAddressInGameModule(addr) && TryReadMemory(&out, reinterpret_cast<const void*>(addr), sizeof(T));
}

template <typename T>
bool WriteGame(uintptr_t rva, T value)
{
	const uintptr_t addr = RvaToAddress(rva);
	return IsAddressInGameModule(addr) && TryWriteMemory(reinterpret_cast<void*>(addr), &value, sizeof(T));
}

bool IsNetworkOffline()
{
	uint8_t flagA = 0;
	uint8_t flagB = 0;
	uint8_t flagC = 0;

	ReadGame(GameOffsets::kNetworkDisconnectFlagA, flagA);
	ReadGame(GameOffsets::kNetworkDisconnectFlagB, flagB);
	ReadGame(GameOffsets::kNetworkDisconnectFlagC, flagC);

	return flagA != 0 || flagB == 1 || flagC == 1;
}

void LogStandbyDiagnostics(uint32_t dialogId, const StandbyRecoveryRule::Context& ctx)
{
	int32_t errCat = 0;
	int32_t errCode = 0;
	int32_t mmState = 0;
	int32_t mmReason = 0;
	int32_t mmErr = 0;
	int32_t createStep = 0;
	int32_t createErr = 0;
	int32_t roomErr = 0;
	int32_t searchResult = 0;
	int32_t searchErr = 0;

	ReadGame(GameOffsets::kRankedStandbyErrorCategory, errCat);
	ReadGame(GameOffsets::kRankedStandbyErrorCode, errCode);
	ReadGame(GameOffsets::kMatchmakingState, mmState);
	ReadGame(GameOffsets::kMatchmakingAbortReason, mmReason);
	ReadGame(GameOffsets::kMatchmakingErrorCode, mmErr);
	ReadGame(GameOffsets::kLobbyCreateErrorStep, createStep);
	ReadGame(GameOffsets::kLobbyCreateErrorCode, createErr);
	ReadGame(GameOffsets::kRoomManagerError, roomErr);
	ReadGame(GameOffsets::kLobbySearchResult, searchResult);
	ReadGame(GameOffsets::kLobbySearchError, searchErr);

	NetLog::Write(
		"standby abort: dialog=0x%x standby=%d state=%d exit=%d offline=%d | "
		"errCat=%d errCode=%d mm=%d/%d/%d create=%d/%d room=%d search=%d/%d",
		static_cast<unsigned>(dialogId), ctx.inTrainingStandby ? 1 : 0, static_cast<int>(ctx.standbyState),
		static_cast<int>(ctx.exitReason), ctx.networkOffline ? 1 : 0, static_cast<int>(errCat),
		static_cast<int>(errCode), static_cast<int>(mmState), static_cast<int>(mmReason), static_cast<int>(mmErr),
		static_cast<int>(createStep), static_cast<int>(createErr), static_cast<int>(roomErr),
		static_cast<int>(searchResult), static_cast<int>(searchErr));
}

void __stdcall DetourAbortTrainingStandby(uint32_t dialogId)
{
	InterlockedExchange(&g_lastDialogId, static_cast<LONG>(dialogId));

	uint8_t standbyFlag = 0;
	int32_t standbyState = 0;
	int32_t exitReason = 0;

	ReadGame(GameOffsets::kTrainingStandbyFlag, standbyFlag);
	ReadGame(GameOffsets::kTrainingStandbyState, standbyState);
	ReadGame(GameOffsets::kTrainingStandbyExitReason, exitReason);

	StandbyRecoveryRule::Context ctx = {};
	ctx.enabled = g_enabled != 0;
	ctx.inTrainingStandby = standbyFlag != 0;
	ctx.standbyState = standbyState;
	ctx.exitReason = exitReason;
	ctx.networkOffline = IsNetworkOffline();
	ctx.dialogId = dialogId;

	LogStandbyDiagnostics(dialogId, ctx);

	const uint64_t nowMs = GetTickCount64();
	const StandbyRecoveryRule::Decision decision = g_tracker.Evaluate(ctx, nowMs);

	if (decision.action == StandbyRecoveryRule::Action::RestartFromActive)
	{
		const uintptr_t restartAddr = CodeSignatures::Address(GameOffsets::kFnRestartTrainingStandby);

		if (IsAddressInGameModule(restartAddr))
		{
			WriteGame(GameOffsets::kTrainingStandbyPromptState, static_cast<int32_t>(0));
			reinterpret_cast<RestartStandby_t>(restartAddr)(1);
			InterlockedIncrement(&g_recoveredCount);
			NetLog::Write("standby recovery: suppressed dialog 0x%x, restarting queue in training (%d/%d in %us)",
				static_cast<unsigned>(dialogId), decision.retriesInWindow,
				StandbyRecoveryRule::kMaxRetriesPerWindow,
				static_cast<unsigned>(StandbyRecoveryRule::kWindowMs / 1000));
			return;
		}
	}
	else if (decision.action == StandbyRecoveryRule::Action::ClearRestartError)
	{
		if (WriteGame(GameOffsets::kRankedStandbyErrorCategory, static_cast<int32_t>(0)))
		{
			InterlockedIncrement(&g_recoveredCount);
			NetLog::Write("standby recovery: cleared restart error for dialog 0x%x (%d/%d in %us)",
				static_cast<unsigned>(dialogId), decision.retriesInWindow,
				StandbyRecoveryRule::kMaxRetriesPerWindow,
				static_cast<unsigned>(StandbyRecoveryRule::kWindowMs / 1000));
			return;
		}
	}

	InterlockedIncrement(&g_passThroughCount);
	NetLog::Write("standby recovery: passing through dialog 0x%x (%s, %d/%d)",
		static_cast<unsigned>(dialogId), StandbyRecoveryRule::RejectReasonName(decision.rejectReason),
		decision.retriesInWindow, StandbyRecoveryRule::kMaxRetriesPerWindow);
	g_abortHook.Original()(dialogId);
}

uint32_t __cdecl DetourPollTrainingStandbyStop()
{
	uint8_t standbyFlag = 0;

	if (!ReadGame(GameOffsets::kTrainingStandbyFlag, standbyFlag) || standbyFlag == 0)
	{
		g_tracker.ClearCooldown();
		return g_pollStopHook.Original()();
	}

	const uint64_t nowMs = GetTickCount64();

	if (g_tracker.IsCoolingDown(nowMs))
	{
		int32_t standbyState = 0;
		int32_t outerState = 0;
		int32_t stopFlag = 0;
		int32_t errCat = 0;

		ReadGame(GameOffsets::kTrainingStandbyState, standbyState);
		ReadGame(GameOffsets::kRankedStandbyOuterState, outerState);
		ReadGame(GameOffsets::kRankedStandbyStopFlag, stopFlag);
		ReadGame(GameOffsets::kRankedStandbyErrorCategory, errCat);

		// Once the old lobby teardown has finished, hold the restart until the backoff expires.
		if (standbyState == StandbyRecoveryRule::kStateRestarting && outerState == 4 && stopFlag == 2 && errCat == 0)
			return 0;

		const uint32_t ret = g_pollStopHook.Original()();
		return (ret & 0xffu) != 0 ? (ret & ~0xffu) : ret;
	}

	g_tracker.ClearCooldown();
	return g_pollStopHook.Original()();
}

}

bool StandbyRecovery::Install()
{
	if (g_installed)
		return true;

	if (!IsMeasuredGameBuild())
	{
		LOG("StandbyRecovery: unsupported game build, left alone");
		return false;
	}

	const bool abortOk = g_abortHook.InstallRva(GameOffsets::kFnAbortTrainingStandby, &DetourAbortTrainingStandby);
	const bool pollOk = g_pollStopHook.InstallRva(GameOffsets::kFnPollTrainingStandbyStop,
		&DetourPollTrainingStandbyStop);
	const bool restartResolved = IsAddressInGameModule(CodeSignatures::Address(GameOffsets::kFnRestartTrainingStandby));

	g_installed = abortOk && restartResolved;
	SetEnabled(g_modVals.standbyErrorRecovery);

	LOG("StandbyRecovery: installed (abort=%d poll=%d restart=%d, enabled=%d)",
		abortOk ? 1 : 0, pollOk ? 1 : 0, restartResolved ? 1 : 0, g_modVals.standbyErrorRecovery ? 1 : 0);
	return g_installed;
}

void StandbyRecovery::SetEnabled(bool enabled)
{
	InterlockedExchange(&g_enabled, enabled ? 1 : 0);

	if (!enabled)
		g_tracker.Reset();
}

StandbyRecovery::Stats StandbyRecovery::GetStats()
{
	Stats stats = {};
	stats.installed = g_installed;
	stats.enabled = g_enabled != 0;
	stats.recoveredCount = g_recoveredCount;
	stats.passThroughCount = g_passThroughCount;
	stats.lastDialogId = static_cast<uint32_t>(g_lastDialogId);
	return stats;
}
