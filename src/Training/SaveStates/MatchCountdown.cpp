#include "Training/SaveStates/MatchCountdown.h"

#include "Training/SaveStates/RecordingState.h"
#include "Training/StopTime.h"

namespace {

DummyInputState g_dummyAtStart;

bool HasHitstopOfItsOwn()
{
	int count = 0;
	int capacity = 0;
	return !StopTime::ReadQueueState(count, capacity) || count > 0;
}

void RewindDummy()
{
	RecordingStates::RewindDummy(g_dummyAtStart);
}

}

void MatchCountdown::Start(int frames, FrameStepper::BeforeResumeFn beforeLastHeldFrame)
{
	if (frames <= 0)
		return;

	// The queue is part of a save state, and holding with hitstop would replace what the state brought.
	if (!FrameStepper::PausesWithHitstop() || HasHitstopOfItsOwn())
	{
		FrameStepper::StartCountdown(frames, beforeLastHeldFrame);
		return;
	}

	// Hitstop stops the characters, not the inputs: a dummy recording would play through the countdown.
	RecordingStates::CaptureDummy(g_dummyAtStart);
	FrameStepper::StartHitstopCountdown(frames, &RewindDummy);
}
