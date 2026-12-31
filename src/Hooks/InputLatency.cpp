#include "Hooks/InputLatency.h"

#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/Harness/InjectedKeys.h"
#include "Core/Input/DelayLine.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Hooks/ImportPatch.h"
#include "Hooks/InputProbe.h"

#include <Windows.h>

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

#include <algorithm>
#include <cmath>
#include <memory>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace {

constexpr int kKeys = 256;
constexpr int kFirstKey = 8;
constexpr uint8_t kKeyDown = 0x80;

// A GetAsyncKeyState costs about 1 us, so a full sweep every millisecond takes a quarter of a core.
constexpr int kUnusedKeyRounds = 8;

constexpr int kXInputSlots = 4;
constexpr WORD kXInputGetStateOrdinal = 2;
constexpr DWORD kDeadSlotRetryMs = 1000;
constexpr int kPads = 8;
constexpr DWORD kPadStateSize = 0x110;

constexpr int kHistory = 128;
constexpr LONGLONG kPeriod100ns = -10000;
constexpr DWORD kTimerGiveUpMs = 20;
constexpr DWORD kStopWaitMs = 300;
constexpr int64_t kUsPerSecond = 1000000;
constexpr float kUsPerMs = 1000.0f;
constexpr float kStepsPerMs = 10.0f;
constexpr LONG kUsPerStep = 100;

struct Keyboard
{
	uint8_t down[kKeys / 8];

	bool IsDown(int key) const
	{
		return (down[key / 8] & (1 << (key % 8))) != 0;
	}

	void Set(int key, bool pressed)
	{
		const uint8_t bit = static_cast<uint8_t>(1 << (key % 8));
		down[key / 8] = static_cast<uint8_t>(pressed ? down[key / 8] | bit : down[key / 8] & ~bit);
	}
};

struct XInputState
{
	DWORD packet;
	uint8_t pad[12];
};

struct PadState
{
	uint8_t bytes[kPadStateSize];
};

struct Histories
{
	DelayLine<Keyboard, kHistory> keyboard;
	DelayLine<XInputState, kHistory> xinput[kXInputSlots];
	DelayLine<PadState, kHistory> pads[kPads];
};

using XInputGetState_t = DWORD(WINAPI*)(DWORD, XInputState*);

XInputGetState_t g_xinputGetState = nullptr;
SRWLOCK g_lock = SRWLOCK_INIT;
std::unique_ptr<Histories> g_histories;
HANDLE g_thread = nullptr;
volatile LONG g_stop = 0;
volatile LONG g_delayUs = 0;

int64_t NowUs()
{
	static const int64_t frequency = []
	{
		LARGE_INTEGER value = {};
		QueryPerformanceFrequency(&value);
		return value.QuadPart;
	}();

	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);

	return now.QuadPart / frequency * kUsPerSecond + now.QuadPart % frequency * kUsPerSecond / frequency;
}

LONG DelayUs()
{
	return InterlockedCompareExchange(&g_delayUs, 0, 0);
}

template <typename State>
void Record(DelayLine<State, kHistory>& line, const State& state)
{
	AcquireSRWLockExclusive(&g_lock);
	line.Push(NowUs(), state);
	ReleaseSRWLockExclusive(&g_lock);
}

template <typename State>
void Forget(DelayLine<State, kHistory>& line)
{
	AcquireSRWLockExclusive(&g_lock);
	line.Clear();
	ReleaseSRWLockExclusive(&g_lock);
}

template <typename State>
bool Delayed(const DelayLine<State, kHistory>& line, State& out)
{
	const int64_t time = NowUs() - DelayUs();

	AcquireSRWLockShared(&g_lock);
	const bool found = line.At(time, out);
	ReleaseSRWLockShared(&g_lock);

	return found;
}

class Sampler
{
public:
	void Tick()
	{
		SampleKeyboard();
		SampleXInput();
		SamplePads();
	}

private:
	void SampleKeyboard()
	{
		const bool reaches = HotkeyFocus() || g_modVals.backgroundKeyboard;
		m_round = (m_round + 1) % kUnusedKeyRounds;

		for (int key = kFirstKey; key < kKeys; ++key)
		{
			if (!m_used.IsDown(key) && key % kUnusedKeyRounds != m_round)
				continue;

			const bool down = InjectedKeys::IsDown(key) || (reaches && (GetAsyncKeyState(key) & 0x8000) != 0);
			m_keyboard.Set(key, down);

			if (down)
				m_used.Set(key, true);
		}

		Record(g_histories->keyboard, m_keyboard);
	}

	void SampleXInput()
	{
		if (g_xinputGetState == nullptr)
			return;

		const DWORD tick = GetTickCount();

		for (int slot = 0; slot < kXInputSlots; ++slot)
		{
			if (!m_slotLive[slot] && m_slotTried[slot] && tick - m_slotTick[slot] < kDeadSlotRetryMs)
				continue;

			XInputState state = {};
			m_slotTried[slot] = true;
			m_slotTick[slot] = tick;
			m_slotLive[slot] = g_xinputGetState(static_cast<DWORD>(slot), &state) == ERROR_SUCCESS;

			if (m_slotLive[slot])
				Record(g_histories->xinput[slot], state);
			else
				Forget(g_histories->xinput[slot]);
		}
	}

	void SamplePads()
	{
		const int count = (std::min)(InputProbe::GetPadDeviceCount(), kPads);

		for (int i = 0; i < count; ++i)
		{
			IDirectInputDevice8A* const device = static_cast<IDirectInputDevice8A*>(InputProbe::GetPadDevice(i));
			PadState state = {};

			device->Poll();

			if (SUCCEEDED(device->GetDeviceState(kPadStateSize, state.bytes)))
				Record(g_histories->pads[i], state);
			else
				Forget(g_histories->pads[i]);
		}
	}

	Keyboard m_keyboard = {};
	Keyboard m_used = {};
	int m_round = 0;
	bool m_slotLive[kXInputSlots] = {};
	bool m_slotTried[kXInputSlots] = {};
	DWORD m_slotTick[kXInputSlots] = {};
};

void WaitOneMillisecond(HANDLE timer)
{
	LARGE_INTEGER due = {};
	due.QuadPart = kPeriod100ns;

	if (timer == nullptr || !SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
	{
		Sleep(1);
		return;
	}

	WaitForSingleObject(timer, kTimerGiveUpMs);
}

DWORD WINAPI SamplerThread(LPVOID)
{
	InputProbe::MarkSamplerThread();
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

	const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
		TIMER_ALL_ACCESS);
	Sampler sampler;

	while (InterlockedCompareExchange(&g_stop, 0, 0) == 0)
	{
		sampler.Tick();
		WaitOneMillisecond(timer);
	}

	if (timer != nullptr)
		CloseHandle(timer);

	return 0;
}

bool Stop()
{
	if (g_thread == nullptr)
		return true;

	InterlockedExchange(&g_stop, 1);

	if (WaitForSingleObject(g_thread, kStopWaitMs) != WAIT_OBJECT_0)
		return false;

	CloseHandle(g_thread);
	g_thread = nullptr;
	return true;
}

void ForgetEverything()
{
	Forget(g_histories->keyboard);

	for (auto& line : g_histories->xinput)
		Forget(line);

	for (auto& line : g_histories->pads)
		Forget(line);
}

void Start()
{
	const bool running = g_thread != nullptr && InterlockedCompareExchange(&g_stop, 0, 0) == 0;

	if (running || !Stop())
		return;

	if (g_histories == nullptr)
		g_histories = std::make_unique<Histories>();

	ForgetEverything();
	InterlockedExchange(&g_stop, 0);
	g_thread = CreateThread(nullptr, 0, &SamplerThread, nullptr, 0, nullptr);

	if (g_thread == nullptr)
		LOG("input latency: could not start the sampler thread");
}

bool IsDelaying()
{
	return DelayUs() > 0 && g_thread != nullptr;
}

DWORD WINAPI HookedXInputGetState(DWORD slot, XInputState* state)
{
	const DWORD result = g_xinputGetState(slot, state);

	if (result != ERROR_SUCCESS || state == nullptr || slot >= kXInputSlots || !IsDelaying())
		return result;

	Delayed(g_histories->xinput[slot], *state);
	return result;
}

LONG ToDelayUs(float milliseconds)
{
	const float clamped = (std::max)(0.0f, (std::min)(milliseconds, InputLatency::kMostMs));
	return std::lround(clamped * kStepsPerMs) * kUsPerStep;
}

}

void InputLatency::Install()
{
	const bool patched = ImportPatch::ReplaceOrdinal(GetModuleHandleA(nullptr), "XINPUT1_3.dll",
		kXInputGetStateOrdinal, reinterpret_cast<void*>(&HookedXInputGetState),
		reinterpret_cast<void**>(&g_xinputGetState));

	LOG("input latency: XInput pads %s be delayed", patched ? "can" : "cannot");

	SetMilliseconds(g_modVals.extraInputDelayMs);
}

void InputLatency::Shutdown()
{
	InterlockedExchange(&g_delayUs, 0);
	Stop();
}

float InputLatency::Milliseconds()
{
	return DelayUs() / kUsPerMs;
}

void InputLatency::SetMilliseconds(float milliseconds)
{
	const LONG delay = ToDelayUs(milliseconds);

	g_modVals.extraInputDelayMs = delay / kUsPerMs;

	if (delay > 0)
		Start();

	InterlockedExchange(&g_delayUs, delay);

	if (delay == 0)
		Stop();
}

void InputLatency::Save()
{
	Settings::SaveFloat("Input", "ExtraInputDelayMs", g_modVals.extraInputDelayMs);
}

void InputLatency::ApplyKeyboard(uint8_t* keyState)
{
	Keyboard keyboard = {};

	if (!IsDelaying() || !Delayed(g_histories->keyboard, keyboard))
		return;

	for (int key = kFirstKey; key < kKeys; ++key)
		keyState[key] = static_cast<uint8_t>((keyState[key] & ~kKeyDown) | (keyboard.IsDown(key) ? kKeyDown : 0));
}

void InputLatency::ApplyPad(void* device, void* state, unsigned long size)
{
	if (size != kPadStateSize || !IsDelaying())
		return;

	const int count = (std::min)(InputProbe::GetPadDeviceCount(), kPads);

	for (int i = 0; i < count; ++i)
	{
		if (InputProbe::GetPadDevice(i) != device)
			continue;

		PadState delayed = {};

		if (Delayed(g_histories->pads[i], delayed))
			memcpy(state, delayed.bytes, kPadStateSize);

		return;
	}
}
