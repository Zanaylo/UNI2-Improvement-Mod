#pragma once

#include "Training/FrameStepper.h"

namespace MatchCountdown
{
	void Start(int frames, FrameStepper::BeforeResumeFn beforeLastHeldFrame);
}
