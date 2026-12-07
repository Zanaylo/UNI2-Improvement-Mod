#include "Game/Audio/WinVoiceWatch.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Audio/WinVoiceVerdict.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/SceneWatch.h"

#include <Windows.h>

#include <cstring>

namespace {

struct Sample
{
	uint32_t state;
	uint32_t started;
	uint32_t mode;
	uint32_t bytesRead;
	uint32_t size;
	uint32_t readThread;
	uint32_t cancel;
};

bool g_inScreen = false;
unsigned g_screens = 0;
Sample g_last = {};
WinVoiceVerdict::Screen g_screen = {};

uint32_t ReadAt(uintptr_t address)
{
	uint32_t value = 0;
	TryReadDword(reinterpret_cast<const void*>(address), value);
	return value;
}

uint32_t ReadGlobal(uintptr_t rva)
{
	return ReadAt(RvaToAddress(rva));
}

Sample Take()
{
	const uintptr_t player = RvaToAddress(GameOffsets::kWinVoicePlayer);
	const uintptr_t file = player + GameOffsets::kVoicePlayerFile;

	Sample sample = {};
	sample.state = ReadAt(player + GameOffsets::kVoicePlayerState);
	sample.started = ReadGlobal(GameOffsets::kWinVoiceStarted);
	sample.mode = ReadAt(file + GameOffsets::kVoiceFileMode);
	sample.bytesRead = ReadAt(file + GameOffsets::kVoiceFileBytesRead);
	sample.size = ReadAt(file + GameOffsets::kVoiceFileSize);
	sample.readThread = ReadAt(file + GameOffsets::kVoiceFileReadThread);
	sample.cancel = ReadAt(file + GameOffsets::kVoiceFileCancel);
	return sample;
}

bool IsPlayback(uint32_t state)
{
	return state >= GameOffsets::kVoiceStatePlaying && state < GameOffsets::kVoiceFileClosed;
}

const char* SourceOf(uint32_t mode)
{
	switch (mode)
	{
	case GameOffsets::kVoiceFileLoose:
		return "loose file";
	case GameOffsets::kVoiceFileArchive:
		return "game archive";
	case GameOffsets::kVoiceFileClosed:
		return "closed";
	}

	return "unknown";
}

void Note(const Sample& sample)
{
	g_screen.loaded |= sample.state == GameOffsets::kVoiceStateLoaded;
	g_screen.started |= sample.started != 0;
	g_screen.reachedPlayback |= IsPlayback(sample.state);

	if (sample.mode == GameOffsets::kVoiceFileClosed)
		return;

	g_screen.fileSize = sample.size;
	g_screen.bytesRead = sample.bytesRead;
}

void Begin()
{
	g_inScreen = true;
	++g_screens;
	g_last = {};
	g_screen = {};

	LOG("WinVoice: screen %u, chara %d, message type %d number %d", g_screens,
		static_cast<int>(ReadGlobal(GameOffsets::kWinMessageChara)),
		static_cast<int>(ReadGlobal(GameOffsets::kWinMessageType)),
		static_cast<int>(ReadGlobal(GameOffsets::kWinMessageNumber)));
}

DWORD ProcessHandles()
{
	DWORD count = 0;
	GetProcessHandleCount(GetCurrentProcess(), &count);
	return count;
}

void End()
{
	g_inScreen = false;

	const WinVoiceVerdict::Outcome outcome = WinVoiceVerdict::Judge(g_screen);

	LOG("WinVoice: screen %u ended: %s (read %u of %u bytes), process handles %lu", g_screens,
		WinVoiceVerdict::Describe(outcome), g_screen.bytesRead, g_screen.fileSize, ProcessHandles());
}

void LogSample(const Sample& sample)
{
	LOG("WinVoice: state %u, started %u, %s, read %u of %u, read thread %s, cancel %u", sample.state,
		sample.started, SourceOf(sample.mode), sample.bytesRead, sample.size,
		sample.readThread != 0 ? "open" : "none", sample.cancel);
}

}

void WinVoiceWatch::OnFrame()
{
	const bool inScreen = SceneWatch::Current() == GameOffsets::kSceneWinDemo;

	if (!inScreen)
	{
		if (g_inScreen)
			End();

		return;
	}

	if (!g_inScreen)
		Begin();

	const Sample sample = Take();

	if (memcmp(&sample, &g_last, sizeof(sample)) == 0)
		return;

	g_last = sample;
	Note(sample);
	LogSample(sample);
}
