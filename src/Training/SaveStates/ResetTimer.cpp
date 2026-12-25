#include "Training/SaveStates/ResetTimer.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Training/Meter/FrameMeter.h"
#include "Training/SaveStates/MatchCountdown.h"
#include "Training/SaveStates/ResetCountdown.h"

namespace {

constexpr int kBattleModeTutorial = 4;
constexpr uint32_t kRoundReady = 0;
constexpr uint32_t kNoCommand = 0;

ResetCountdown g_countdown;

bool Read(uintptr_t rva, uint32_t& out)
{
	return TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), out);
}

bool IsTrainingMode()
{
	return GameState::IsTrainingBattle() && GameState::GetBattleMode() < kBattleModeTutorial;
}

}

void ResetTimer::BeforeTick()
{
	if (!IsTrainingMode() || !GameState::AllowsTrainingTools())
	{
		g_countdown.Forget();
		return;
	}

	uint32_t counter = 0;
	uint32_t phase = 0;
	uint32_t command = 0;

	if (!Read(GameOffsets::kFrameCounterA, counter) || !Read(GameOffsets::kRoundPhase, phase) ||
		!Read(GameOffsets::kTrainingSaveStateCommand, command))
	{
		return;
	}

	const FrameMeter::AutoPauseConfig config = FrameMeter::GetAutoPause();

	if (g_countdown.OnTick({ counter, phase == kRoundReady, command != kNoCommand }) && config.countdownOnReset)
		MatchCountdown::Start(config.resumeDelayFrames, nullptr);
}

bool ResetTimer::IsWaiting()
{
	return g_countdown.IsWaiting() && FrameMeter::GetAutoPause().countdownOnReset;
}

bool ResetTimer::TakeLoadFromReset()
{
	return g_countdown.TakeLoadFromReset();
}

void ResetTimer::OnStateLoaded()
{
	g_countdown.OnStateLoaded();
}

void ResetTimer::Forget()
{
	g_countdown.Forget();
}
