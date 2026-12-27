#include "Game/Audio/OldSoundNumbers.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Audio/OldSoundNumbersRule.h"
#include "Game/Battle/BalanceRules.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Subtitles/SubtitleWatch.h"
#include "Hooks/GameHook.h"

#include <cstdint>
#include <cstring>

namespace {

typedef int(__fastcall* SePlayFn)(void* self, void* unused, const char* group, int index, void* params);

constexpr uint32_t kListsFirst = 0x0c;
constexpr uint32_t kListsLast = 0x10;
constexpr uint32_t kListName = 0x08;
constexpr uint32_t kListNameCapacity = 0x1c;
constexpr uint32_t kShortName = 0x10;
constexpr uint32_t kListSounds = 0x20;
constexpr uint32_t kListSoundsLast = 0x24;
constexpr uint32_t kSoundPlayer = 0x08;
constexpr int kMostLists = 64;
constexpr int kNameBytes = 16;
constexpr int kNoteLimit = 64;

struct Noted
{
	char group[kNameBytes];
	int index;
};

GameHook<SePlayFn> g_hook("SePlayNumbers");
Noted g_noted[kNoteLimit] = {};
int g_count = 0;

bool Read(uint32_t address, uint32_t& out)
{
	return TryReadDword(reinterpret_cast<const void*>(static_cast<uintptr_t>(address)), out);
}

bool IsNamed(uint32_t list, const char* group)
{
	uint32_t capacity = 0;
	uint32_t name = list + kListName;

	if (!Read(list + kListNameCapacity, capacity) || (capacity >= kShortName && !Read(name, name)))
		return false;

	return strcmp(reinterpret_cast<const char*>(static_cast<uintptr_t>(name)), group) == 0;
}

uint32_t ListOf(uint32_t manager, const char* group)
{
	uint32_t first = 0;
	uint32_t last = 0;

	if (!Read(manager + kListsFirst, first) || !Read(manager + kListsLast, last))
		return 0;

	for (int i = 0; i < kMostLists && first + i * 4 < last; ++i)
	{
		uint32_t list = 0;

		if (Read(first + i * 4, list) && list != 0 && IsNamed(list, group))
			return list;
	}

	return 0;
}

bool IsSilent(uint32_t manager, const char* group, int index)
{
	uint32_t sounds = 0;
	uint32_t last = 0;
	uint32_t sound = 0;
	uint32_t player = 0;
	const uint32_t list = ListOf(manager, group);

	if (list == 0 || index < 0 || !Read(list + kListSounds, sounds) || !Read(list + kListSoundsLast, last))
		return false;

	if (static_cast<uint32_t>(index) >= (last - sounds) / 4)
		return true;

	return Read(sounds + index * 4, sound) && (sound == 0 || (Read(sound + kSoundPlayer, player) && player == 0));
}

bool AlreadyNoted(const char* group, int index)
{
	for (int i = 0; i < g_count; ++i)
	{
		if (g_noted[i].index == index && strcmp(g_noted[i].group, group) == 0)
			return true;
	}

	return false;
}

int __fastcall HookedSePlay(void* self, void* unused, const char* group, int index, void* params)
{
	index = OldSoundNumbers::Now(group, index);

	const int played = g_hook.Original()(self, unused, group, index, params);

	if (played == 0)
		OldSoundNumbers::NoteSilent(self, group, index);

	return played;
}

}

bool OldSoundNumbers::Install()
{
	if (SubtitleWatch::IsAvailable() || g_hook.IsLive())
		return true;

	const bool installed = g_hook.InstallRva(GameOffsets::kFnSePlay, &HookedSePlay);

	LOG("OldSoundNumbers: %s", installed ? "on" : "the sound player could not be hooked");
	return installed;
}

int OldSoundNumbers::Now(const char* group, int index)
{
	return OldSoundNumbersRule::Now(BalanceRules::ActiveRuleset() != BalanceRules::Ruleset::Uni2, group, index);
}

void OldSoundNumbers::NoteSilent(const void* manager, const char* group, int index)
{
	if (group == nullptr || g_count >= kNoteLimit || BalanceRules::ActiveRuleset() == BalanceRules::Ruleset::Uni2 ||
		AlreadyNoted(group, index) ||
		!IsSilent(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(manager)), group, index))
	{
		return;
	}

	strncpy_s(g_noted[g_count].group, group, _TRUNCATE);
	g_noted[g_count].index = index;
	++g_count;

	LOG("OldSoundNumbers: nothing to play for %s %d in %s", group, index,
		BalanceRules::RulesetShortName(BalanceRules::ActiveRuleset()));
}
