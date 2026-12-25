#pragma once

#include "Game/Replays/ReplaySnapshot.h"
#include "Game/Replays/TakeoverStatus.h"

namespace ReplayTakeover
{
	typedef const ReplaySnapshot* (*RestartPointFn)();

	bool Install(RestartPointFn restartPoint);

	TakeoverStatus Read();
	bool IsActive();

	bool Capture(ReplaySnapshot& out);
	bool Restart();
}
