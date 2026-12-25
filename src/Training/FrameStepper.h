#pragma once

#include <cstdint>

namespace FrameStepper
{
	enum class FreezeMode
	{
		TickSuppress,
		StopTime
	};

	typedef bool (*CatchUpFn)();
	typedef void (*BeforeResumeFn)();

	constexpr int kMostCatchUpUpdates = 7;

	bool Initialize();
	bool IsImplemented();
	bool IsAvailable();

	void Update();

	bool IsPaused();
	bool IsFrozen();
	bool ConsumeSteppedFlag();

	bool NeedsFrozenFrameReplay();
	bool SuppressesTicks();

	void SetPaused(bool paused);
	void TogglePaused();
	void RequestStep(int frames);

	void RequestRepaint();

	FreezeMode GetMode();
	void SetMode(FreezeMode mode);

	FreezeMode GetEffectiveMode();
	bool IsModeForced();
	bool IsModeSupported(FreezeMode mode);
	const char* GetModeName(FreezeMode mode);

	int GetStopTimeFrames();
	int GetStopTimeRefreshTicks();
	void SetStopTimeTuning(int frames, int refreshTicks);

	int GetStepSize();
	void SetStepSize(int frames);

	int GetResumeCountdown();

	void SetManualResumeDelay(int frames);
	void SetPausedAutomatically(int resumeDelayFrames);

	void FreezeFor(int frames, FreezeMode mode);
	void StartCountdown(int frames, BeforeResumeFn beforeResume);
	void StartHitstopCountdown(int frames, BeforeResumeFn onRelease);
	bool PausesWithHitstop();

	uint64_t GetSuppressedFrames();
	uint64_t GetCallCount();

	void SetCatchUp(CatchUpFn fn);
}
