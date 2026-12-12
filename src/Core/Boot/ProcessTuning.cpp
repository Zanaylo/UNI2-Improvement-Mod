#include "Core/Boot/ProcessTuning.h"

#include "Core/Boot/Compat.h"
#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Game/Display/PumpWait.h"

#include <mmsystem.h>

#pragma comment(lib, "winmm.lib")

namespace {

constexpr UINT kTimerPeriodMs = 1;
constexpr DWORD kReassertGuardMs = 200;

constexpr int kProcessPowerThrottling = 4;
constexpr ULONG kThrottlingVersion = 1;
constexpr ULONG kThrottlingExecutionSpeed = 0x1;
constexpr ULONG kThrottlingIgnoreTimerResolution = 0x4;

struct PowerThrottlingState
{
	ULONG version;
	ULONG controlMask;
	ULONG stateMask;
};

using SetProcessInformation_t = BOOL(WINAPI*)(HANDLE, int, void*, DWORD);
using AvSetMmThreadCharacteristicsW_t = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
using AvRevertMmThreadCharacteristics_t = BOOL(WINAPI*)(HANDLE);

bool g_initialized = false;
bool g_timerPeriodHeld = false;
bool g_throttlingOptedOut = false;
DWORD g_lastReassertTick = 0;

HANDLE g_mmcssHandle = nullptr;
DWORD g_mmcssThreadId = 0;
bool g_mmcssResolved = false;
AvSetMmThreadCharacteristicsW_t g_avSetMmThreadCharacteristics = nullptr;
AvRevertMmThreadCharacteristics_t g_avRevertMmThreadCharacteristics = nullptr;

HWND g_window = nullptr;

void ResolveAvrt()
{
	if (g_mmcssResolved)
		return;

	g_mmcssResolved = true;

	const HMODULE avrt = LoadLibraryA("avrt.dll");
	if (avrt == nullptr)
		return;

	g_avSetMmThreadCharacteristics = reinterpret_cast<AvSetMmThreadCharacteristicsW_t>(
		GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW"));
	g_avRevertMmThreadCharacteristics = reinterpret_cast<AvRevertMmThreadCharacteristics_t>(
		GetProcAddress(avrt, "AvRevertMmThreadCharacteristics"));
}

void RegisterMmcss()
{
	if (g_mmcssHandle != nullptr)
		return;

	ResolveAvrt();
	if (g_avSetMmThreadCharacteristics == nullptr)
		return;

	DWORD taskIndex = 0;
	g_mmcssHandle = g_avSetMmThreadCharacteristics(L"Games", &taskIndex);
	if (g_mmcssHandle != nullptr)
	{
		g_mmcssThreadId = GetCurrentThreadId();
		LOG("Process tuning: game thread registered with MMCSS Games");
	}
}

void RevertMmcss()
{
	if (g_mmcssHandle == nullptr)
		return;

	if (g_avRevertMmThreadCharacteristics != nullptr)
		g_avRevertMmThreadCharacteristics(g_mmcssHandle);

	g_mmcssHandle = nullptr;
	g_mmcssThreadId = 0;
}

SetProcessInformation_t ResolveSetProcessInformation()
{
	static SetProcessInformation_t resolved = nullptr;
	static bool tried = false;

	if (tried)
		return resolved;

	tried = true;

	const HMODULE kernel32 = GetModuleHandleA("kernel32.dll");
	if (kernel32 == nullptr)
		return nullptr;

	resolved = reinterpret_cast<SetProcessInformation_t>(
		GetProcAddress(kernel32, "SetProcessInformation"));

	return resolved;
}

bool WriteThrottlingState(ULONG controlMask)
{
	const SetProcessInformation_t setProcessInformation = ResolveSetProcessInformation();
	if (setProcessInformation == nullptr)
		return false;

	PowerThrottlingState state = {};
	state.version = kThrottlingVersion;
	state.controlMask = controlMask;
	state.stateMask = 0;

	return setProcessInformation(GetCurrentProcess(), kProcessPowerThrottling, &state,
		sizeof(state)) != FALSE;
}

void OptOutOfThrottling()
{
	if (WriteThrottlingState(kThrottlingExecutionSpeed | kThrottlingIgnoreTimerResolution) ||
		WriteThrottlingState(kThrottlingExecutionSpeed))
	{
		g_throttlingOptedOut = true;
	}
}

void ReleaseThrottlingOptOut()
{
	if (!g_throttlingOptedOut)
		return;

	WriteThrottlingState(0);
	g_throttlingOptedOut = false;
}

void HoldTimerPeriod()
{
	if (g_timerPeriodHeld || timeBeginPeriod(kTimerPeriodMs) != TIMERR_NOERROR)
		return;

	g_timerPeriodHeld = true;
}

void ReleaseTimerPeriod()
{
	if (!g_timerPeriodHeld)
		return;

	timeEndPeriod(kTimerPeriodMs);
	g_timerPeriodHeld = false;
}


}

void ProcessTuning::Initialize()
{
	if (g_initialized)
		return;

	g_initialized = true;
	Apply();
	PumpWait::Apply();

	LOG("Process tuning applied (timer period held=%d, throttling opt-out=%d)",
		g_timerPeriodHeld ? 1 : 0, g_throttlingOptedOut ? 1 : 0);
}

void ProcessTuning::Apply()
{
	if (!g_initialized)
		return;

	if (g_modVals.timerResolution)
		HoldTimerPeriod();
	else
		ReleaseTimerPeriod();

	if (g_modVals.powerThrottlingOptOut && !Compat::SafeMode())
		OptOutOfThrottling();
	else
		ReleaseThrottlingOptOut();

}

void ProcessTuning::SetWindow(HWND window)
{
	if (window == nullptr || g_window == window)
		return;

	g_window = window;
	Apply();
	PumpWait::Apply();
}

void ProcessTuning::OnGameThread()
{
	const bool wanted = g_modVals.gameThreadPriority && !Compat::SafeMode();

	if (wanted)
	{
		if (g_mmcssHandle == nullptr)
			RegisterMmcss();
		return;
	}

	if (g_mmcssHandle != nullptr && GetCurrentThreadId() == g_mmcssThreadId)
		RevertMmcss();
}

void ProcessTuning::Reassert()
{
	if (!g_initialized)
		return;

	const DWORD now = GetTickCount();
	if (now - g_lastReassertTick < kReassertGuardMs)
		return;

	g_lastReassertTick = now;

	if (g_modVals.timerResolution)
	{
		if (g_timerPeriodHeld)
		{
			timeEndPeriod(kTimerPeriodMs);
			g_timerPeriodHeld = false;
		}
		HoldTimerPeriod();
	}

	Apply();
}

bool ProcessTuning::HoldsTimerPeriod()
{
	return g_timerPeriodHeld;
}

bool ProcessTuning::OptedOutOfThrottling()
{
	return g_throttlingOptedOut;
}

bool ProcessTuning::IsGameThreadBoosted()
{
	return g_mmcssHandle != nullptr;
}

void ProcessTuning::Shutdown()
{
	if (g_mmcssHandle != nullptr && GetCurrentThreadId() == g_mmcssThreadId)
		RevertMmcss();

	ReleaseTimerPeriod();

	g_window = nullptr;
	g_initialized = false;
}
