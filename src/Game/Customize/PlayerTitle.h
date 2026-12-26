#pragma once

#include "Game/Engine/GameOffsets.h"

namespace PlayerTitle
{
	bool Read(int side, char (&shiftJis)[GameOffsets::kCardTitleTextBytes]);
}
