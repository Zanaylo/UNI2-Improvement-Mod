#pragma once

#include <cstdint>

namespace WinVoiceVerdict
{
	enum class Outcome
	{
		NotLoaded,
		NeverStarted,
		ReadNotFinished,
		ReadShort,
		Played
	};

	struct Screen
	{
		bool loaded;
		bool started;
		bool reachedPlayback;
		uint32_t fileSize;
		uint32_t bytesRead;
	};

	Outcome Judge(const Screen& screen);
	const char* Describe(Outcome outcome);
}
