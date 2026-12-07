#include "Game/Audio/WinVoiceVerdict.h"

WinVoiceVerdict::Outcome WinVoiceVerdict::Judge(const Screen& screen)
{
	if (!screen.loaded && !screen.reachedPlayback)
		return Outcome::NotLoaded;

	if (!screen.started)
		return Outcome::NeverStarted;

	if (!screen.reachedPlayback)
		return Outcome::ReadNotFinished;

	if (screen.fileSize == 0 || screen.bytesRead != screen.fileSize)
		return Outcome::ReadShort;

	return Outcome::Played;
}

const char* WinVoiceVerdict::Describe(Outcome outcome)
{
	switch (outcome)
	{
	case Outcome::NotLoaded:
		return "the voice file was never loaded";
	case Outcome::NeverStarted:
		return "loaded, but the screen ended before the voice started";
	case Outcome::ReadNotFinished:
		return "started, but the file read had not finished when the screen ended";
	case Outcome::ReadShort:
		return "playback began with only part of the file read, so the game dropped it";
	case Outcome::Played:
		return "played";
	}

	return "unknown";
}
