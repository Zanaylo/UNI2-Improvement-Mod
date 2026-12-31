#include "Training/FrameStepper.h"

#include "Core/ThreadRole.h"
#include "Core/Profiler.h"
#include "Core/SpikeWatch.h"
#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CharaTracker.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Battle/KeyboardSeat.h"
#include "Game/Engine/HitboxData.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Engine/SceneWatch.h"
#include "Game/Replays/ReplayState.h"
#include "Hooks/GameHook.h"
#include "Training/Dummy/DummyRecorder.h"
#include "Training/Meter/FrameMeter.h"
#include "Training/Meter/GrdWatch.h"
#include "Training/Meter/LateDefenceNotice.h"
#include "Training/Meter/ReloadMeter.h"
#include "Training/Meter/StateRecorder.h"
#include "Training/Dummy/PlayerControl.h"
#include "Training/Combo/ComboRunner.h"
#include "Training/SaveStates/ResetTimer.h"
#include "Training/SaveStates/TakeoverSaveStates.h"
#include "Training/StopTime.h"
#include "Game/Engine/CodeSignatures.h"

#include <MinHook.h>
#include <Windows.h>

namespace {

using FrameUpdate_t = void(__fastcall*)(void*, void*);

constexpr int kDefaultStopTimeFrames = 120;
constexpr int kDefaultRefreshTicks = 60;

GameHook<FrameUpdate_t> g_frameUpdateHook("BattleFrameUpdate");

bool g_initialized = false;
bool g_hooked = false;
bool g_paused = false;
int g_manualResumeDelay = 0;
int g_pendingResumeDelay = 0;
int g_resumeCountdown = 0;
bool g_steppedSinceLastPresent = false;
int g_pendingSteps = 0;
int g_stepSize = 1;
bool g_repaintRequested = false;

FrameStepper::FreezeMode g_mode = FrameStepper::FreezeMode::TickSuppress;
FrameStepper::FreezeMode g_modeBeforeHold = FrameStepper::FreezeMode::TickSuppress;
bool g_holding = false;
FrameStepper::BeforeResumeFn g_beforeResume = nullptr;
FrameStepper::BeforeResumeFn g_onRelease = nullptr;

int g_stopTimeFrames = kDefaultStopTimeFrames;
int g_refreshTicks = kDefaultRefreshTicks;
int g_ticksSinceApply = 0;

bool g_stopTimeHeld = false;

void ReleaseStopTime()
{
	if (!g_stopTimeHeld)
		return;

	StopTime::ApplyAll(0);
	g_stopTimeHeld = false;
}

void EndHold()
{
	g_beforeResume = nullptr;
	g_onRelease = nullptr;

	if (!g_holding)
		return;

	g_holding = false;
	g_mode = g_modeBeforeHold;
}

void ForgetPause()
{
	EndHold();
	g_paused = false;
	g_pendingSteps = 0;
	g_resumeCountdown = 0;
	g_pendingResumeDelay = 0;
	g_stopTimeHeld = false;
}

void BeginHold(int frames, FrameStepper::FreezeMode mode)
{
	if (!g_holding)
		g_modeBeforeHold = g_mode;

	g_holding = true;
	g_onRelease = nullptr;
	g_stopTimeHeld = false;
	FrameStepper::FreezeFor(frames, mode);
}

bool CanHold(int frames)
{
	return frames > 0 && !OnlineState::IsOnline() && GameState::AllowsTrainingTools();
}

void ReleaseHold()
{
	const FrameStepper::BeforeResumeFn onRelease = g_onRelease;
	EndHold();

	if (onRelease == nullptr)
		return;

	ReleaseStopTime();
	onRelease();
}

uint64_t g_callCount = 0;
uint64_t g_suppressedFrames = 0;
FrameStepper::CatchUpFn g_catchUp = nullptr;

void SampleObservers()
{
	{
		Profiler::Scope scope(Profiler::Section_TickMeter);
		FrameMeter::SampleFromGameThread();
		GrdWatch::SampleFromGameThread();
		ReloadMeter::SampleFromGameThread();
	}

	Profiler::Scope scope(Profiler::Section_TickRecorder);
	StateRecorder::SampleFromGameThread();
}

void RunGameUpdate(void* outputByte, void* unused)
{
	Profiler::Scope scope(Profiler::Section_TickGame);
	const bool watching = SpikeWatch::IsActive();
	const int64_t began = watching ? Profiler::Now() : 0;

	g_frameUpdateHook.Original()(outputByte, unused);

	if (watching)
		SpikeWatch::Add(SpikeReport::Cost_GameUpdate, Profiler::Now() - began);
}

void AdvanceGame(void* outputByte, void* unused)
{
	RunGameUpdate(outputByte, unused);
	LateDefenceNotice::SampleFromGameThread();
}

void __fastcall HookedFrameUpdate(void* outputByte, void* unused)
{
	ThreadRole::Mark(ThreadRole::Role_Game);
	++g_callCount;

	CharaTracker::OnBattleTick();
	MemoryMap::InvalidateEffectSlotCache();
	HitboxData::InvalidateFrameCache();

	TakeoverSaveStates::OnGameTick();
	ResetTimer::BeforeTick();

	{
		Profiler::Scope scope(Profiler::Section_TickDummy);
		DummyRecorder::Update();
	}

	const bool allowed = GameState::AllowsTrainingTools();

	if (allowed)
		StopTime::ServiceRequest();
	else
		ForgetPause();

	if (g_paused && g_resumeCountdown > 0 && allowed)
	{
		if (--g_resumeCountdown <= 0)
		{
			g_resumeCountdown = 0;
			g_paused = false;
			ReleaseHold();

			if (g_stopTimeHeld)
			{
				StopTime::RequestOneShot(0);
				g_stopTimeHeld = false;
			}
		}
		else if (g_resumeCountdown == 1 && g_beforeResume != nullptr)
		{
			g_beforeResume();
		}
	}

	const bool freezing = g_paused && allowed;

	if (freezing && FrameStepper::GetEffectiveMode() == FrameStepper::FreezeMode::StopTime &&
		(g_holding || !FrameMeter::IsSuperFlashRunning()))
	{

		const bool advancing = g_pendingSteps > 0;

		if (g_pendingSteps > 0)
		{
			ReleaseStopTime();
			g_ticksSinceApply = g_refreshTicks;
			--g_pendingSteps;
			g_steppedSinceLastPresent = true;
		}
		else
		{
			if (g_ticksSinceApply >= g_refreshTicks)
			{
				if (StopTime::ApplyAll(g_stopTimeFrames))
				{
					g_ticksSinceApply = 0;
					g_stopTimeHeld = true;
				}
			}
			else
			{
				++g_ticksSinceApply;
			}

			++g_suppressedFrames;
		}

		if (advancing)
		{
			AdvanceGame(outputByte, unused);
			SampleObservers();
		}
		else
		{
			RunGameUpdate(outputByte, unused);
		}

		Profiler::EndTickFrame();
		return;
	}

	if (freezing)
	{
		if (g_pendingSteps <= 0 && g_repaintRequested && StopTime::IsAvailable() &&
			!FrameMeter::IsSuperFlashRunning() && StopTime::ApplyAll(g_stopTimeFrames))
		{
			g_repaintRequested = false;
			g_stopTimeHeld = true;
			g_ticksSinceApply = 0;
			g_steppedSinceLastPresent = true;
			++g_suppressedFrames;

			RunGameUpdate(outputByte, unused);

			Profiler::EndTickFrame();
			return;
		}

		if (g_pendingSteps <= 0)
		{
			g_repaintRequested = false;
			++g_suppressedFrames;

			if (outputByte != nullptr)
				*static_cast<uint8_t*>(outputByte) = 0;

			return;
		}

		ReleaseStopTime();
		--g_pendingSteps;
		g_steppedSinceLastPresent = true;
	}

	ComboRunner::BeforeTick();
	PlayerControl::OnFrameUpdate();
	KeyboardSeat::OnFrameUpdate();

	AdvanceGame(outputByte, unused);

	for (int extra = 0; extra < FrameStepper::kMostCatchUpUpdates && g_catchUp != nullptr && g_catchUp(); ++extra)
		AdvanceGame(outputByte, unused);

	const bool showingHeldFrame = g_holding && g_resumeCountdown > 0;

	if (!showingHeldFrame)
		SampleObservers();

	ComboRunner::AfterTick();
	Profiler::EndTickFrame();
}

}

void FrameStepper::SetCatchUp(CatchUpFn fn)
{
	g_catchUp = fn;
}

bool FrameStepper::Initialize()
{
	if (g_initialized)
		return g_hooked;

	g_initialized = true;

	void* target = reinterpret_cast<void*>(CodeSignatures::Address(GameOffsets::kFnFrameUpdate));

	if (!g_frameUpdateHook.Install(target, &HookedFrameUpdate))
		return false;

	g_hooked = true;
	StopTime::Initialize();
	DummyRecorder::Install();
	DummyRecorder::SetFrameCounterRva(static_cast<uintptr_t>(g_modVals.recordFrameCounterRva));

	FrameMeter::AutoPauseConfig autoPause = FrameMeter::UnpackAutoPause(g_modVals.autoPauseMode);
	for (int i = 0; i < FrameMeter::kComboStops && i < 4; ++i)
		autoPause.comboStop[i] = g_modVals.autoPauseComboStops[i];

	for (int i = 0; i < FrameMeter::kComboStops && i < 4; ++i)
		autoPause.blockStop[i] = g_modVals.autoPauseBlockStops[i];

	autoPause.resumeDelayFrames = g_modVals.resumeDelayFrames;

	FrameMeter::SetAutoPause(autoPause);

	const FreezeMode requested = g_modVals.freezeMode == 1 ? FreezeMode::StopTime
		: FreezeMode::TickSuppress;
	if (IsModeSupported(requested))
		g_mode = requested;

	LOG("FrameStepper hooked the main tick at 0x%p, stop time %s, mode %s",
		target, StopTime::IsAvailable() ? "available" : "unavailable", GetModeName(g_mode));
	return true;
}

bool FrameStepper::IsImplemented()
{
	return g_hooked;
}

bool FrameStepper::IsAvailable()
{
	return g_hooked && GameState::AllowsTrainingTools();
}

bool FrameStepper::IsPaused()
{
	return g_paused;
}

bool FrameStepper::IsFrozen()
{
	return g_paused && g_hooked && GameState::AllowsTrainingTools();
}

bool FrameStepper::SuppressesTicks()
{
	if (GetEffectiveMode() == FreezeMode::TickSuppress)
		return true;

	return !g_holding && FrameMeter::IsSuperFlashRunning();
}

bool FrameStepper::NeedsFrozenFrameReplay()
{
	return IsFrozen() && SuppressesTicks();
}

bool FrameStepper::ConsumeSteppedFlag()
{
	const bool stepped = g_steppedSinceLastPresent;
	g_steppedSinceLastPresent = false;
	return stepped;
}

void FrameStepper::SetPaused(bool paused)
{
	if (paused && !GameState::AllowsTrainingTools())
		return;

	if (g_paused == paused)
	{

		if (paused)
		{
			g_resumeCountdown = 0;
			g_beforeResume = nullptr;
		}

		return;
	}

	if (!paused && g_pendingResumeDelay > 0)
	{
		g_resumeCountdown = g_pendingResumeDelay;
		g_pendingSteps = 0;
		return;
	}

	g_paused = paused;
	g_pendingSteps = 0;
	g_resumeCountdown = 0;
	EndHold();

	if (paused)
	{
		g_steppedSinceLastPresent = true;
		g_pendingResumeDelay = g_manualResumeDelay;

		if (g_pendingResumeDelay > 0 && IsModeSupported(FreezeMode::StopTime) &&
			!ReplayState::IsPlaying())
		{
			g_mode = FreezeMode::StopTime;
		}
	}

	g_ticksSinceApply = g_refreshTicks;

	if (!paused && g_stopTimeHeld)
	{
		StopTime::RequestOneShot(0);
		g_stopTimeHeld = false;
	}
}

void FrameStepper::TogglePaused()
{
	SetPaused(!g_paused);
}

void FrameStepper::RequestStep(int frames)
{
	if (!g_paused)
		return;

	g_pendingSteps += frames > 0 ? frames : 1;
}

void FrameStepper::RequestRepaint()
{
	if (!IsFrozen() || !SuppressesTicks() || ReplayState::IsPlaying())
		return;

	g_repaintRequested = true;
}

FrameStepper::FreezeMode FrameStepper::GetMode()
{
	return g_mode;
}

FrameStepper::FreezeMode FrameStepper::GetEffectiveMode()
{
	if (ReplayState::IsPlaying())
		return FreezeMode::TickSuppress;

	return g_mode;
}

bool FrameStepper::IsModeForced()
{
	return ReplayState::IsPlaying();
}

void FrameStepper::SetMode(FreezeMode mode)
{
	if (g_mode == mode || !IsModeSupported(mode))
		return;

	SetPaused(false);
	g_mode = mode;

	LOG("FrameStepper freeze mode set to %s", GetModeName(mode));
}

bool FrameStepper::IsModeSupported(FreezeMode mode)
{
	return mode != FreezeMode::StopTime || StopTime::IsAvailable();
}

const char* FrameStepper::GetModeName(FreezeMode mode)
{
	return mode == FreezeMode::StopTime ? "Hitstun Stop" : "Tick stop";
}

int FrameStepper::GetStopTimeFrames()
{
	return g_stopTimeFrames;
}

int FrameStepper::GetStopTimeRefreshTicks()
{
	return g_refreshTicks;
}

void FrameStepper::SetStopTimeTuning(int frames, int refreshTicks)
{
	g_stopTimeFrames = frames < 2 ? 2 : (frames > 600 ? 600 : frames);

	const int maxRefresh = g_stopTimeFrames - 1;
	g_refreshTicks = refreshTicks < 1 ? 1 : (refreshTicks > maxRefresh ? maxRefresh : refreshTicks);
}

int FrameStepper::GetStepSize()
{
	return g_stepSize;
}

void FrameStepper::SetStepSize(int frames)
{
	g_stepSize = frames < 1 ? 1 : (frames > 60 ? 60 : frames);
}

int FrameStepper::GetResumeCountdown()
{
	return g_resumeCountdown;
}

void FrameStepper::FreezeFor(int frames, FreezeMode mode)
{
	if (frames <= 0 || OnlineState::IsOnline() || !GameState::AllowsTrainingTools())
		return;

	g_beforeResume = nullptr;

	if (IsModeSupported(mode))
		g_mode = mode;

	if (!g_paused)
		g_steppedSinceLastPresent = true;

	g_paused = true;
	g_pendingSteps = 0;
	g_pendingResumeDelay = 0;
	g_resumeCountdown = frames;
	g_ticksSinceApply = g_refreshTicks;
}

void FrameStepper::StartCountdown(int frames, BeforeResumeFn beforeResume)
{
	if (!CanHold(frames))
		return;

	BeginHold(frames, FreezeMode::TickSuppress);
	g_beforeResume = beforeResume;

	// The picture on screen is still the one from before the load or reset: a held tick draws nothing.
	RequestStep(1);
}

void FrameStepper::StartHitstopCountdown(int frames, BeforeResumeFn onRelease)
{
	if (!CanHold(frames))
		return;

	BeginHold(frames, FreezeMode::StopTime);
	g_onRelease = onRelease;
}

bool FrameStepper::PausesWithHitstop()
{
	const FreezeMode mode = g_holding ? g_modeBeforeHold : g_mode;
	return mode == FreezeMode::StopTime && IsModeSupported(mode) && !ReplayState::IsPlaying();
}

void FrameStepper::SetManualResumeDelay(int frames)
{
	g_manualResumeDelay = frames < 0 ? 0 : frames;
}

void FrameStepper::SetPausedAutomatically(int resumeDelayFrames)
{
	SetPaused(true);

	if (g_paused)
		g_pendingResumeDelay = resumeDelayFrames < 0 ? 0 : resumeDelayFrames;
}

uint64_t FrameStepper::GetSuppressedFrames()
{
	return g_suppressedFrames;
}

uint64_t FrameStepper::GetCallCount()
{
	return g_callCount;
}

void FrameStepper::Update()
{
	if (SceneWatch::Raw() == GameOffsets::kSceneBattle)
		return;

	ForgetPause();
	ResetTimer::Forget();
}
