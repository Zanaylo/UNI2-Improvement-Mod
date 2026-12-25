#include "Network/RoomDataGuard.h"

#include "Core/logger.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"
#include "Network/NetLog.h"

#include <Windows.h>

#include <cstring>

namespace {

using HexDecodeFn = int(__stdcall*)(void* destination, const char* hex);

constexpr size_t kMostHexChars = GameOffsets::kRoomBlobBufferBytes * 2;

GameHook<HexDecodeFn> g_hook("RoomBlobHexDecode");
volatile LONG g_trimmed = 0;
long g_reported = 0;

// Every caller decodes into a fixed 0x400-byte buffer but the decoder writes strlen/2 bytes, so a room whose
// lobby data holds an over-long hex blob overflows the reader's stack. Steam allows up to 8192 chars per value.
int __stdcall HookedHexDecode(void* destination, const char* hex)
{
	if (hex[RoomDataGuard::SafeHexChars(hex)] == '\0')
		return g_hook.Original()(destination, hex);

	char trimmed[kMostHexChars + 1];
	std::memcpy(trimmed, hex, kMostHexChars);
	trimmed[kMostHexChars] = '\0';

	InterlockedIncrement(&g_trimmed);
	return g_hook.Original()(destination, trimmed);
}

}

size_t RoomDataGuard::SafeHexChars(const char* hex)
{
	size_t at = 0;

	while (at <= kMostHexChars && hex[at] != '\0')
		++at;

	return at > kMostHexChars ? kMostHexChars : at;
}

bool RoomDataGuard::Install()
{
	const bool installed = g_hook.InstallRva(GameOffsets::kFnRoomBlobHexDecode, &HookedHexDecode);

	LOG("RoomDataGuard: over-long room data blobs are trimmed before decode: %s", installed ? "yes" : "NO");
	return installed;
}

void RoomDataGuard::OnFrame()
{
	const long trimmed = Trimmed();

	if (trimmed == g_reported)
		return;

	g_reported = trimmed;
	NetLog::Write("room data guard: trimmed so far %ld over-long room blob(s)", trimmed);
}

long RoomDataGuard::Trimmed()
{
	return g_trimmed;
}
