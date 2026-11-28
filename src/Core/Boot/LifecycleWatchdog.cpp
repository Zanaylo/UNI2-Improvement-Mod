#include "Core/Boot/LifecycleWatchdog.h"

#include "Core/Boot/LifecycleRules.h"
#include "Core/Boot/Modules.h"
#include "Core/Boot/crashdump.h"
#include "Core/Config/IniStore.h"
#include "Core/logger.h"
#include "D3D9/Device/DeviceHooks.h"

#include <Windows.h>

#include <cstdio>

namespace {

constexpr DWORD kBootPollMs = 500;
constexpr DWORD kClosePollMs = 250;
constexpr UINT kBootStallExitCode = 0xB007;

DWORD g_startedAt = 0;
HANDLE g_closingEvent = nullptr;
volatile LONG g_closing = 0;
volatile LONG g_closingAt = 0;
volatile LONG g_started = 0;

BOOL CALLBACK FindVisibleOwnWindow(HWND window, LPARAM found)
{
	DWORD process = 0;
	GetWindowThreadProcessId(window, &process);

	if (process != GetCurrentProcessId() || !IsWindowVisible(window))
		return TRUE;

	*reinterpret_cast<bool*>(found) = true;
	return FALSE;
}

bool GameWindowExists()
{
	if (DeviceHooks::PresentCount() > 0)
		return true;

	bool found = false;
	EnumWindows(&FindVisibleOwnWindow, reinterpret_cast<LPARAM>(&found));
	return found;
}

const char* StageText()
{
	const char* const stage = Modules::RunningStage();
	return stage != nullptr ? stage : "none, every boot stage had finished";
}

void End(UINT exitCode)
{
	Ini::FlushOnExit();
	FlushLogger();
	TerminateProcess(GetCurrentProcess(), exitCode);
}

void DumpBootStall(unsigned long sinceStartMs)
{
	char reason[256] = {};
	sprintf_s(reason, "the game window had not appeared %lu s after start, mod boot stage running: %s",
		sinceStartMs / 1000, StageText());

	LOG_ERROR("Lifecycle: %s", reason);
	WriteHangDump(reason);
}

void EndBootStall(unsigned long sinceStartMs)
{
	LOG_ERROR("Lifecycle: the game window never appeared (%lu s). The process is ended so the game can be "
		"started again without closing it by hand.", sinceStartMs / 1000);
	End(kBootStallExitCode);
}

void EndAfterClose(unsigned long sinceCloseMs)
{
	char reason[192] = {};
	sprintf_s(reason, "the game window closed %lu s ago and the process was still running", sinceCloseMs / 1000);

	LOG_ERROR("Lifecycle: %s. Ending it so Steam sees the game closed.", reason);
	WriteHangDump(reason);
	End(0);
}

void WatchBoot()
{
	bool dumped = false;

	for (;;)
	{
		if (GameWindowExists())
			return;

		if (InterlockedCompareExchange(&g_closing, 0, 0) != 0)
			return;

		LifecycleRules::State state = {};
		state.sinceStartMs = GetTickCount() - g_startedAt;
		state.bootDumped = dumped;

		switch (LifecycleRules::Decide(state))
		{
		case LifecycleRules::Action::DumpBootStall:
			DumpBootStall(state.sinceStartMs);
			dumped = true;
			break;
		case LifecycleRules::Action::EndBootStall:
			EndBootStall(state.sinceStartMs);
			return;
		default:
			break;
		}

		if (WaitForSingleObject(g_closingEvent, kBootPollMs) == WAIT_OBJECT_0)
			return;
	}
}

void WatchClose()
{
	WaitForSingleObject(g_closingEvent, INFINITE);

	for (;;)
	{
		LifecycleRules::State state = {};
		state.sinceStartMs = GetTickCount() - g_startedAt;
		state.windowSeen = true;
		state.closing = true;
		state.sinceCloseMs = GetTickCount() - static_cast<DWORD>(InterlockedCompareExchange(&g_closingAt, 0, 0));

		if (LifecycleRules::Decide(state) == LifecycleRules::Action::EndAfterClose)
		{
			EndAfterClose(state.sinceCloseMs);
			return;
		}

		Sleep(kClosePollMs);
	}
}

DWORD WINAPI Watch(LPVOID)
{
	WatchBoot();
	WatchClose();
	return 0;
}

}

void LifecycleWatchdog::Start()
{
	if (InterlockedExchange(&g_started, 1) != 0)
		return;

	g_startedAt = GetTickCount();
	g_closingEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);

	if (g_closingEvent == nullptr)
		return;

	const HANDLE thread = CreateThread(nullptr, 0, &Watch, nullptr, 0, nullptr);

	if (thread == nullptr)
	{
		LOG("Lifecycle: the watchdog could not be started (error %lu)", GetLastError());
		return;
	}

	CloseHandle(thread);
}

void LifecycleWatchdog::OnGameWindowClosing()
{
	if (InterlockedExchange(&g_closing, 1) != 0)
		return;

	InterlockedExchange(&g_closingAt, static_cast<LONG>(GetTickCount()));
	LOG("Lifecycle: the game window is closing");

	if (g_closingEvent != nullptr)
		SetEvent(g_closingEvent);
}

bool LifecycleWatchdog::IsClosing()
{
	return InterlockedCompareExchange(&g_closing, 0, 0) != 0;
}
