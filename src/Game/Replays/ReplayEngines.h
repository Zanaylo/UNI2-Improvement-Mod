#pragma once

#include "Game/Replays/ReplayEngineTag.h"

#include <Windows.h>

namespace ReplayEngines
{
	void Observe();

	ReplayEngineTag::Tag At(const SYSTEMTIME& saved);
	uint32_t EngineOf(int patchIndex);
}
