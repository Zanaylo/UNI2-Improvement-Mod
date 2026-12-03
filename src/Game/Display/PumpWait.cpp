#include "Game/Display/PumpWait.h"

#include "Core/Boot/Compat.h"
#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Replays/ReplayState.h"
#include "Hooks/GameHook.h"

#include <intrin.h>

#include <algorithm>

namespace {

constexpr DWORD kMaxSubstitutedMs = 2;
constexpr int kWindow = 240;
constexpr int kMaxDrainPerPass = 32;

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

using SleepFn = void(WINAPI*)(DWORD);

GameHook<SleepFn> g_sleepHook("Sleep");

bool g_installed = false;
volatile LONG g_enabled = 0;
volatile LONG g_skipPostPresent = 0;

DWORD g_pumpThreadId = 0;
DWORD g_pumpThreadChecked = 0;
HWND g_gameWindow = nullptr;

uintptr_t g_gameThreadSleepReturn = 0;
uintptr_t g_postPresentSleepReturn = 0;
uintptr_t g_replaySkipFrameAddress = 0;
uintptr_t g_replayPausedAddress = 0;
uintptr_t g_replayFastForwardBlockAddress = 0;
uintptr_t g_replayFastForwardAddress = 0;

LARGE_INTEGER g_frequency = {};

CRITICAL_SECTION g_lock;
bool g_lockReady = false;

double g_waits[kWindow] = {};
int g_waitCount = 0;
int g_waitNext = 0;

unsigned g_signalled = 0;
unsigned g_timedOut = 0;
unsigned g_passedThrough = 0;

HANDLE ThreadTimer()
{
	static thread_local HANDLE timer = nullptr;

	if (timer == nullptr)
	{
		timer = CreateWaitableTimerExW(nullptr, nullptr,
			CREATE_WAITABLE_TIMER_MANUAL_RESET | CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
			TIMER_ALL_ACCESS);
	}

	return timer;
}

bool SleepPrecisely(DWORD milliseconds)
{
	HANDLE const timer = ThreadTimer();
	if (timer == nullptr)
		return false;

	LARGE_INTEGER due = {};
	due.QuadPart = -(static_cast<LONGLONG>(milliseconds) * 10000);

	if (!SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
		return false;

	return WaitForSingleObject(timer, milliseconds + 20) != WAIT_FAILED;
}

DWORD ResolvePumpThread()
{
	if (g_pumpThreadId != 0)
		return g_pumpThreadId;

	const DWORD now = GetTickCount();
	if (g_pumpThreadChecked != 0 && now - g_pumpThreadChecked < 500)
		return 0;

	g_pumpThreadChecked = now;

	uint32_t handle = 0;
	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kWindowHandle)), handle))
		return 0;

	if (handle == 0)
		return 0;

	DWORD process = 0;
	const DWORD thread = GetWindowThreadProcessId(reinterpret_cast<HWND>(handle), &process);

	if (thread == 0 || process != GetCurrentProcessId())
		return 0;

	g_gameWindow = reinterpret_cast<HWND>(handle);
	g_pumpThreadId = thread;
	LOG("[PumpWait] pump thread is %lu", thread);
	return g_pumpThreadId;
}

bool IsWindowMinimized()
{
	if (g_gameWindow == nullptr)
		ResolvePumpThread();

	return g_gameWindow != nullptr && IsIconic(g_gameWindow) != FALSE;
}

bool DrainQueuedMessages()
{
	MSG message = {};
	int drained = 0;

	while (drained < kMaxDrainPerPass && PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE) != FALSE)
	{
		if (message.message == WM_QUIT)
		{
			PostQuitMessage(static_cast<int>(message.wParam));
			return true;
		}

		TranslateMessage(&message);
		DispatchMessageA(&message);
		++drained;
	}

	return drained > 0;
}

void RecordWait(double microseconds, DWORD result)
{
	if (!g_lockReady)
		return;

	EnterCriticalSection(&g_lock);

	g_waits[g_waitNext] = microseconds;
	g_waitNext = (g_waitNext + 1) % kWindow;
	if (g_waitCount < kWindow)
		++g_waitCount;

	if (result == WAIT_TIMEOUT)
		++g_timedOut;
	else
		++g_signalled;

	LeaveCriticalSection(&g_lock);
}

bool ReadReplayFastForwardFlags()
{
	if (g_replayFastForwardAddress == 0 || g_replayFastForwardBlockAddress == 0 ||
		g_replayPausedAddress == 0)
	{
		return false;
	}

	bool active = false;

	__try
	{
		const uint8_t held = *reinterpret_cast<const uint8_t*>(g_replayFastForwardAddress);
		const uint8_t blocked = *reinterpret_cast<const uint8_t*>(g_replayFastForwardBlockAddress);
		const uint32_t paused = *reinterpret_cast<const uint32_t*>(g_replayPausedAddress);
		const uint8_t skipped = g_replaySkipFrameAddress != 0
			? *reinterpret_cast<const uint8_t*>(g_replaySkipFrameAddress) : 0;

		active = skipped != 0 || (held != 0 && blocked == 0 && paused == 0);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		active = false;
	}

	return active;
}

bool IsReplayFastForwarding()
{
	return ReplayState::IsPlaying() && ReadReplayFastForwardFlags();
}

void WINAPI HookedSleep(DWORD milliseconds)
{
	const bool pumpEnabled = InterlockedCompareExchange(&g_enabled, 0, 0) != 0;
	const bool skipPostPresent = InterlockedCompareExchange(&g_skipPostPresent, 0, 0) != 0;
	const bool replayFastForward = IsReplayFastForwarding();

	if ((!pumpEnabled && !skipPostPresent && !replayFastForward) || milliseconds > kMaxSubstitutedMs)
	{
		++g_passedThrough;
		g_sleepHook.Original()(milliseconds);
		return;
	}

	const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());

	if (replayFastForward && g_gameThreadSleepReturn != 0 && caller == g_gameThreadSleepReturn)
		return;

	if (skipPostPresent &&
		((g_postPresentSleepReturn != 0 && caller == g_postPresentSleepReturn) ||
			(g_gameThreadSleepReturn != 0 && caller == g_gameThreadSleepReturn)) &&
		!IsWindowMinimized())
	{
		return;
	}

	if (!pumpEnabled)
	{
		++g_passedThrough;
		g_sleepHook.Original()(milliseconds);
		return;
	}

	if (GetCurrentThreadId() != ResolvePumpThread())
	{
		if (milliseconds == 0 || !SleepPrecisely(milliseconds))
		{
			++g_passedThrough;
			g_sleepHook.Original()(milliseconds);
		}

		return;
	}

	if (DrainQueuedMessages())
		return;

	DWORD mask = QS_SENDMESSAGE;
	if (pumpEnabled && g_modVals.pumpWaitAllInput)
		mask = QS_ALLINPUT;

	const DWORD flags = (pumpEnabled && g_modVals.pumpWaitAllInput) ? MWMO_INPUTAVAILABLE : 0u;

	LARGE_INTEGER before = {};
	QueryPerformanceCounter(&before);

	const DWORD result = MsgWaitForMultipleObjectsEx(0, nullptr, milliseconds, mask, flags);

	if (result == WAIT_FAILED)
	{
		g_sleepHook.Original()(milliseconds);
		return;
	}

	LARGE_INTEGER after = {};
	QueryPerformanceCounter(&after);

	if (g_frequency.QuadPart != 0)
	{
		const double microseconds = static_cast<double>(after.QuadPart - before.QuadPart) *
			1000000.0 / static_cast<double>(g_frequency.QuadPart);
		RecordWait(microseconds, result);
	}
}

}

bool PumpWait::Install()
{
	if (g_installed)
		return true;

	if (!g_lockReady)
	{
		InitializeCriticalSection(&g_lock);
		g_lockReady = true;
	}

	QueryPerformanceFrequency(&g_frequency);

	g_gameThreadSleepReturn = RvaToAddress(GameOffsets::kSiteGameThreadSleepReturn);
	g_postPresentSleepReturn = RvaToAddress(GameOffsets::kSitePostPresentSleepReturn);
	g_replaySkipFrameAddress = RvaToAddress(GameOffsets::kReplaySkipFrame);
	g_replayPausedAddress = RvaToAddress(GameOffsets::kReplayPaused);
	g_replayFastForwardBlockAddress = RvaToAddress(GameOffsets::kReplayFastForwardBlock);
	g_replayFastForwardAddress = RvaToAddress(GameOffsets::kReplayFastForward);

	if (!g_sleepHook.InstallApi("kernel32.dll", "Sleep", &HookedSleep))
	{
		LOG("[PumpWait] could not hook Sleep");
		return false;
	}

	g_installed = true;
	return true;
}

void PumpWait::Apply()
{
	const bool safe = !Compat::SafeMode();
	const bool wantedPump = g_modVals.pumpWait && safe;
	const bool wantedSkip = g_modVals.skipPostPresentSleep && safe;

	if (!g_installed && (wantedPump || wantedSkip))
		Install();

	InterlockedExchange(&g_enabled, wantedPump ? 1 : 0);
	InterlockedExchange(&g_skipPostPresent, wantedSkip ? 1 : 0);
}

void PumpWait::Shutdown()
{
	InterlockedExchange(&g_enabled, 0);
	InterlockedExchange(&g_skipPostPresent, 0);
}

bool PumpWait::IsActive()
{
	return g_installed && InterlockedCompareExchange(&g_enabled, 0, 0) != 0;
}

bool PumpWait::GetWaitStats(double& outMedianUs, double& outP99Us, int& outSamples)
{
	outMedianUs = 0.0;
	outP99Us = 0.0;
	outSamples = 0;

	if (!g_lockReady)
		return false;

	double sorted[kWindow] = {};
	int count = 0;

	EnterCriticalSection(&g_lock);
	count = g_waitCount;
	for (int i = 0; i < count; ++i)
		sorted[i] = g_waits[i];
	LeaveCriticalSection(&g_lock);

	if (count == 0)
		return false;

	std::sort(sorted, sorted + count);

	outSamples = count;
	outMedianUs = sorted[count / 2];
	outP99Us = sorted[count - 1 - count / 100];
	return true;
}

void PumpWait::GetReturnCounts(unsigned& outSignalled, unsigned& outTimedOut,
	unsigned& outPassedThrough)
{
	outSignalled = g_signalled;
	outTimedOut = g_timedOut;
	outPassedThrough = g_passedThrough;
}
