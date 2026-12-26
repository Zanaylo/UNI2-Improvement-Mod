#include "Game/Lobby/RematchFighters.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Lobby/RematchFightersRule.h"
#include "Game/Lobby/RoomSeats.h"
#include "Hooks/GameHook.h"
#include "Network/ModPresence.h"
#include "Network/NetLog.h"

#include <cstdint>

namespace {

using namespace RematchFightersRule;

typedef void(__cdecl* BattleCommandFn)();

GameHook<BattleCommandFn> g_commandHook("RoomBattleCommand");
Loaded g_loaded;
bool g_installed = false;

template <typename T>
T& At(uintptr_t rva)
{
	return *reinterpret_cast<T*>(RvaToAddress(rva));
}

Fighter FighterAt(int side)
{
	const uintptr_t record = GameOffsets::kRoomMatchRecords + side * GameOffsets::kRoomMemberRecordStride;

	return { At<int>(record + GameOffsets::kRoomMemberCharacter), At<int>(record + GameOffsets::kRoomMemberColour) };
}

Fighters NextFighters()
{
	return { { FighterAt(0), FighterAt(1) } };
}

bool MemberReloads(uint16_t member)
{
	if (member >= GameOffsets::kRoomMembers)
		return false;

	return member == RoomSeats::LocalMember() || ModPresence::ReloadsRematch(RoomSeats::SteamIdOf(member));
}

bool IsRematch()
{
	return At<int>(GameOffsets::kRoomMemberChoiceLast) == GameOffsets::kRoomChoiceRematch &&
		(At<uint8_t>(GameOffsets::kRoomFightersKept) != 0 || g_loaded.IsForgotten());
}

void __cdecl HookedCommand()
{
	const Fighters next = NextFighters();
	const Verdict verdict = IsRematch() ? g_loaded.Judge(next, RematchFighters::EveryoneReloads()) : Verdict::Keep;

	if (verdict == Verdict::Reload)
		At<uint8_t>(GameOffsets::kRoomFightersKept) = 0;

	g_commandHook.Original()();

	// Skipping the VS screen also skips the character files, so a new character needs the first match's path.
	if (verdict == Verdict::Reload)
		At<int>(GameOffsets::kBattleCommandSkipVs) = 0;

	if (verdict != Verdict::Keep)
	{
		NetLog::Write("rematch: the fighters changed to %d/%d and %d/%d, %s", next.sides[0].character,
			next.sides[0].colour, next.sides[1].character, next.sides[1].colour,
			verdict == Verdict::Reload ? "loading them again" : "but a player's mod cannot load them, keeping the old ones");
	}

	if (At<int>(GameOffsets::kBattleCommandKeepFighters) == 0)
		g_loaded.Remember(next);
}

}

bool RematchFighters::Install()
{
	g_installed = g_commandHook.InstallRva(GameOffsets::kFnRoomBattleCommand, &HookedCommand);

	if (g_installed)
		ModPresence::AnnounceRematchReload();
	else
		LOG("RematchFighters: this game version has another room start, rematches keep the loaded characters");

	return g_installed;
}

bool RematchFighters::EveryoneReloads()
{
	return g_installed && MemberReloads(RoomSeats::MemberAt(0)) && MemberReloads(RoomSeats::MemberAt(1)) &&
		MemberReloads(RoomSeats::Owner());
}

void RematchFighters::ForgetLoaded()
{
	g_loaded.Forget();
}
