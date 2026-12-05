#include "Game/Missions/MissionHooks.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Missions/MissionCatalog.h"
#include "Game/Missions/Missions.h"
#include "Hooks/GameHook.h"

#include <cstdint>
#include <cstring>

namespace {

using Read_t = uint8_t(__fastcall*)(void*, void*, int);
using Write_t = void(__fastcall*)(void*, void*, int, int);
using WriteSecond_t = void(__fastcall*)(void*, void*, int, int, int);
using Tally_t = void(__fastcall*)(void*, void*, int);
using CategoryCount_t = int(__fastcall*)(void*, void*, unsigned int, unsigned int*, int*, int*);

GameHook<Read_t> g_readHook("MissionClearedRead");
GameHook<Write_t> g_writeHook("MissionClearedWrite");
GameHook<WriteSecond_t> g_writeSecondHook("MissionClearedWriteSecond");
GameHook<Tally_t> g_tallyHook("MissionTally");
GameHook<CategoryCount_t> g_categoryCountHook("MissionCategoryCount");

uint8_t g_shadowFlags[GameOffsets::kMissionFlagBlockBytes];

bool g_tried = false;
bool g_installed = false;
bool g_readSeen = false;
bool g_writeSeen = false;
bool g_tallySeen = false;
bool g_categoryCountSeen = false;

struct MissionList
{
	uintptr_t info = 0;
	uintptr_t list = 0;
	uintptr_t* items = nullptr;
	int count = 0;
	int character = 0;
};

template <typename T>
T Field(uintptr_t base, uintptr_t offset)
{
	return *reinterpret_cast<T*>(base + offset);
}

bool CharacterOf(void* manager, uintptr_t info, int& outCharacter)
{
	const uintptr_t flags = Field<uintptr_t>(info, GameOffsets::kMissionInfoFlags);
	const uintptr_t base = Field<uintptr_t>(reinterpret_cast<uintptr_t>(manager),
		GameOffsets::kMissionManagerFlagsBase);

	if (flags == 0 || base == 0 || flags < base)
		return false;

	outCharacter = static_cast<int>((flags - base) / GameOffsets::kMissionFlagBlockBytes)
		+ GameOffsets::kMissionFlagFirstCharacter;
	return true;
}

bool ListOf(void* manager, MissionList& out)
{
	if (manager == nullptr)
		return false;

	out.info = Field<uintptr_t>(reinterpret_cast<uintptr_t>(manager), GameOffsets::kMissionManagerInfo);

	if (out.info == 0)
		return false;

	out.list = Field<uintptr_t>(out.info, GameOffsets::kMissionInfoList);

	if (out.list == 0)
		return false;

	const uintptr_t begin = Field<uintptr_t>(out.list, GameOffsets::kMissionListBegin);
	const uintptr_t end = Field<uintptr_t>(out.list, GameOffsets::kMissionListEnd);

	if (begin == 0 || end < begin)
		return false;

	out.items = reinterpret_cast<uintptr_t*>(begin);
	out.count = static_cast<int>((end - begin) / sizeof(uintptr_t));
	return CharacterOf(manager, out.info, out.character);
}

int SlotAt(const MissionList& list, int index)
{
	if (index < 0 || index >= list.count || list.items[index] == 0)
		return -1;

	return Field<int>(list.items[index], GameOffsets::kMissionItemSaveSlot);
}

bool AddonSlot(void* manager, int index, int& outCharacter, int& outSlot)
{
	MissionList list;

	if (!ListOf(manager, list))
		return false;

	outCharacter = list.character;
	outSlot = SlotAt(list, index);
	return outSlot >= MissionCatalog::kFirstSlot;
}

void NoteFirst(bool& seen, const char* what, int character, int slot)
{
	if (seen)
		return;

	seen = true;
	LOG("MissionHooks: the game %s an add-on mission (character %d, slot 0x%x)", what, character, slot);
}

uint8_t __fastcall HookedRead(void* manager, void*, int index)
{
	int character = 0;
	int slot = 0;

	if (!AddonSlot(manager, index, character, slot))
		return g_readHook.Original()(manager, nullptr, index);

	NoteFirst(g_readSeen, "read the progress of", character, slot);

	uint8_t value = 0;
	Missions::ClearedAt(character, slot, value);
	return value;
}

void StoreAddon(int character, int slot, int value)
{
	NoteFirst(g_writeSeen, "wrote the progress of", character, slot);
	Missions::StoreAt(character, slot, static_cast<uint8_t>(value));
}

void __fastcall HookedWrite(void* manager, void*, int index, int value)
{
	int character = 0;
	int slot = 0;

	if (!AddonSlot(manager, index, character, slot))
	{
		g_writeHook.Original()(manager, nullptr, index, value);
		return;
	}

	StoreAddon(character, slot, value);
}

void __fastcall HookedWriteSecond(void* manager, void*, int index, int value, int extra)
{
	int character = 0;
	int slot = 0;

	if (!AddonSlot(manager, index, character, slot))
	{
		g_writeSecondHook.Original()(manager, nullptr, index, value, extra);
		return;
	}

	StoreAddon(character, slot, value);
}

int FirstAddon(const MissionList& list)
{
	for (int i = 0; i < list.count; ++i)
	{
		if (SlotAt(list, i) >= MissionCatalog::kFirstSlot)
			return i;
	}

	return -1;
}

// Counted, add-on missions would keep the game's "every mission cleared" reward from ever paying out.
void __fastcall HookedTally(void* manager, void*, int award)
{
	MissionList list;
	const int first = ListOf(manager, list) ? FirstAddon(list) : -1;

	if (first < 0)
	{
		g_tallyHook.Original()(manager, nullptr, award);
		return;
	}

	NoteFirst(g_tallySeen, "tallied a list holding", list.character, MissionCatalog::kFirstSlot);

	uintptr_t* const end = reinterpret_cast<uintptr_t*>(list.list + GameOffsets::kMissionListEnd);
	const uintptr_t realEnd = *end;
	*end = reinterpret_cast<uintptr_t>(list.items + first);

	g_tallyHook.Original()(manager, nullptr, award);

	*end = realEnd;
}

// Tested: without this the add-on category showed (0/1) with its mission cleared, because this count
// reads the flag bytes directly instead of calling the read accessor.
int __fastcall HookedCategoryCount(void* menu, void*, unsigned int row, unsigned int* total, int* cleared, int* mark)
{
	void* const manager = reinterpret_cast<void*>(RvaToAddress(GameOffsets::kMissionManager));
	const uintptr_t info = Field<uintptr_t>(reinterpret_cast<uintptr_t>(manager), GameOffsets::kMissionManagerInfo);
	int character = 0;

	if (info == 0 || !CharacterOf(manager, info, character))
		return g_categoryCountHook.Original()(menu, nullptr, row, total, cleared, mark);

	uintptr_t* const flags = reinterpret_cast<uintptr_t*>(info + GameOffsets::kMissionInfoFlags);
	const uintptr_t realFlags = *flags;
	memcpy(g_shadowFlags, reinterpret_cast<const void*>(realFlags), sizeof(g_shadowFlags));

	if (!Missions::OverlayCleared(character, g_shadowFlags, sizeof(g_shadowFlags)))
		return g_categoryCountHook.Original()(menu, nullptr, row, total, cleared, mark);

	NoteFirst(g_categoryCountSeen, "counted the menu of", character, MissionCatalog::kFirstSlot);

	*flags = reinterpret_cast<uintptr_t>(g_shadowFlags);
	const int result = g_categoryCountHook.Original()(menu, nullptr, row, total, cleared, mark);
	*flags = realFlags;

	return result;
}

}

bool MissionHooks::Install()
{
	if (g_tried)
		return g_installed;

	g_tried = true;
	g_installed = g_readHook.InstallRva(GameOffsets::kFnMissionClearedRead, &HookedRead)
		&& g_writeHook.InstallRva(GameOffsets::kFnMissionClearedWrite, &HookedWrite)
		&& g_writeSecondHook.InstallRva(GameOffsets::kFnMissionClearedWriteSecond, &HookedWriteSecond)
		&& g_tallyHook.InstallRva(GameOffsets::kFnMissionTally, &HookedTally)
		&& g_categoryCountHook.InstallRva(GameOffsets::kFnMissionCategoryCount, &HookedCategoryCount);

	LOG("MissionHooks: %s", g_installed ? "on" : "the mission progress functions were not found, add-on missions are off");
	return g_installed;
}
