#include "Game/Lobby/RoomHeaderGuard.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <cstdint>

namespace {

using OpenHeaderFn = void(__fastcall*)(int* header);

GameHook<OpenHeaderFn> g_openSearchHook("RoomHeaderOpenSearch");
GameHook<OpenHeaderFn> g_openCreateHook("RoomHeaderOpenCreate");
GameHook<OpenHeaderFn> g_openPlainHook("RoomHeaderOpenPlain");

bool IsHeaderLoaded()
{
	uint8_t loaded = 0;
	TryReadMemory(&loaded, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kNetworkHeaderLoaded)), sizeof(loaded));

	return loaded != 0;
}

// The light room screen shown between matches never loads the header layouts, so leaving the room from it
// made the game write to a null layout entry (uni2.exe+0x2082c0).
void OpenIfLoaded(const GameHook<OpenHeaderFn>& hook, int* header)
{
	if (IsHeaderLoaded())
	{
		hook.Original()(header);
		return;
	}

	LOG("RoomHeaderGuard: %s skipped, the header layouts are not loaded", hook.Label());
}

void __fastcall HookedOpenSearch(int* header)
{
	OpenIfLoaded(g_openSearchHook, header);
}

void __fastcall HookedOpenCreate(int* header)
{
	OpenIfLoaded(g_openCreateHook, header);
}

void __fastcall HookedOpenPlain(int* header)
{
	OpenIfLoaded(g_openPlainHook, header);
}

}

bool RoomHeaderGuard::Install()
{
	const bool search = g_openSearchHook.InstallRva(GameOffsets::kFnRoomHeaderOpenSearch, &HookedOpenSearch);
	const bool create = g_openCreateHook.InstallRva(GameOffsets::kFnRoomHeaderOpenCreate, &HookedOpenCreate);
	const bool plain = g_openPlainHook.InstallRva(GameOffsets::kFnRoomHeaderOpenPlain, &HookedOpenPlain);

	return search && create && plain;
}
