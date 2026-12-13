#pragma once

#include "Game/Lobby/OpponentLog.h"

#include <string>

namespace OpponentLogText
{
	constexpr const char* kEmptyMark = "-";

	std::string Format(const OpponentLog::Entry* entries, int count);
	bool IsEmptyMark(const char* field);
}
