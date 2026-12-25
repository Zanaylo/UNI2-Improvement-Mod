#include "Game/Lobby/RoomCharacter.h"

#include "Core/Text/Language.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Characters/AddedCharacters.h"
#include "Game/Characters/GameRoster.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Lobby/RoomSeat.h"
#include "Game/Patches/GamePatches.h"
#include "Network/NetLog.h"
#include "Network/RoomCharacters.h"
#include "Overlay/Hud/Toast.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace {

using RoomCharacterRule::Pick;
using RoomCharacterRule::Reason;

constexpr int kNoMember = -1;
constexpr uint32_t kEmptySlot = 0xffffffff;

int g_lastMissing = -1;
int g_lastHidden = -1;
Reason g_ownReason = Reason::None;

void* Field(void* record)
{
	return static_cast<char*>(record) + GameOffsets::kRoomMemberCharacter;
}

Pick ReadPick(void* record)
{
	Pick pick = {};
	memcpy(&pick, Field(record), sizeof(pick));
	return pick;
}

void WritePick(void* record, const Pick& pick)
{
	memcpy(Field(record), &pick, sizeof(pick));
}

int IndexIn(const void* record, uintptr_t table, int count)
{
	const uintptr_t first = RvaToAddress(table);
	const uintptr_t at = reinterpret_cast<uintptr_t>(record);

	if (at < first || at >= first + count * GameOffsets::kRoomMemberRecordStride)
		return kNoMember;

	return static_cast<int>((at - first) / GameOffsets::kRoomMemberRecordStride);
}

int MemberOf(const void* record)
{
	return IndexIn(record, GameOffsets::kRoomMemberRecords, GameOffsets::kRoomMembers);
}

int MatchSideOf(const void* record)
{
	return IndexIn(record, GameOffsets::kRoomMatchRecords, GameOffsets::kRoomMatchSides);
}

bool IsOwnMatchSide(const void* record)
{
	const int side = MatchSideOf(record);

	return side != kNoMember && side == RoomSeat::Local();
}

bool IsProfile(const void* record)
{
	return reinterpret_cast<uintptr_t>(record) == RvaToAddress(GameOffsets::kNetworkProfile);
}

int LocalMember()
{
	uint16_t local = 0;

	if (!TryReadMemory(&local, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRoomLocalMember)),
		sizeof(local)))
		return kNoMember;

	return local < GameOffsets::kRoomMembers ? local : kNoMember;
}

bool IsAloneInRoom()
{
	const int local = LocalMember();

	for (int member = 0; member < GameOffsets::kRoomMembers; ++member)
	{
		uint32_t slot = kEmptySlot;
		const uintptr_t rva = GameOffsets::kRoomMemberSlots + member * GameOffsets::kRoomMemberNetStride;

		if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), slot))
			return false;

		if (member != local && slot != kEmptySlot)
			return false;
	}

	return true;
}

int PickedCharacter()
{
	uint32_t character = 0;
	const uintptr_t rva = GameOffsets::kNetworkProfile + GameOffsets::kNetworkProfileChara;

	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), character))
		return kNoMember;

	return static_cast<int>(character);
}

Reason WhyReplaced(int picked, int shown)
{
	if (picked == shown)
		return Reason::None;

	return RoomCharacterRule::Judge(picked, AddedCharacters::Shipped(),
		{ false, GamePatches::HasCharacter(picked), true });
}

void TellOwn(int picked, int shown)
{
	const Reason reason = WhyReplaced(picked, shown);

	if (reason == g_ownReason)
		return;

	g_ownReason = reason;

	if (reason == Reason::NotShared)
	{
		Toast::Show(ToastKind::Warning, Tr("Added character hidden"), "%s",
			Tr("Someone in this room doesn't have your character, so you play as Hyde here."));
		return;
	}

	if (reason == Reason::NotInPatch)
	{
		Toast::Show(ToastKind::Warning, Tr("Character not in this patch"), "%s",
			Tr("Your character isn't in this patch, so you play as Hyde here."));
	}
}

bool IsOwn(const void* record)
{
	const int member = MemberOf(record);

	return IsProfile(record) || (member != kNoMember && member == LocalMember());
}

void LogHidden(int character, int standIn, Reason reason)
{
	if (character == g_lastHidden)
		return;

	g_lastHidden = character;

	const char* const why = reason == Reason::NotInPatch ? "is not in the loaded patch" :
		"is not on every side";

	LOG("RoomCharacter: character %d %s, so the room is told character %d", character, why, standIn);
	NetLog::Write("RoomCharacter: character %d %s, so the room is told character %d", character, why, standIn);
}

void LogMissing(int character, int standIn)
{
	if (character == g_lastMissing)
		return;

	g_lastMissing = character;
	LOG("RoomCharacter: a room member uses character %d, which this game does not have, so it is character %d",
		character, standIn);
	NetLog::Write("RoomCharacter: a room member uses character %d, which this game does not have, so it is "
		"character %d", character, standIn);
}

}

// The room owner relays the whole member table to everyone, the picker included, and both sides of a match
// start from it. Changing the table itself keeps every game on the same character.
// A character outside the patch is only swapped on the way out: swapping on arrival would leave two games on
// different characters when they load the patch at different moments.
RoomCharacter::Held RoomCharacter::HoldOutgoing(void* record)
{
	const Pick picked = ReadPick(record);
	const int member = MemberOf(record);
	const bool own = IsOwn(record);
	const bool matchStart = MatchSideOf(record) != kNoMember;
	const std::vector<int> shipped = AddedCharacters::Shipped();

	const RoomCharacterRule::Standing standing = {
		RoomCharacters::SharedByRoom(picked.character) || (member != kNoMember && IsAloneInRoom()),
		GamePatches::HasCharacter(picked.character),
		own || matchStart
	};

	const Reason reason = RoomCharacterRule::Judge(picked.character, shipped, standing);
	const bool replaced = reason != Reason::None;

	Pick sent = picked;

	if (replaced)
	{
		RoomCharacterRule::StandIn(sent, shipped);
		WritePick(record, sent);
		LogHidden(picked.character, sent.character, reason);
	}

	if (IsProfile(record))
		TellOwn(picked.character, sent.character);
	else if (own || IsOwnMatchSide(record))
		TellOwn(PickedCharacter(), sent.character);

	return { replaced && member == kNoMember && !matchStart, picked };
}

void RoomCharacter::Release(void* record, const Held& held)
{
	if (held.restore)
		WritePick(record, held.pick);
}

// The room avatar is looked up by this number in a list built from the game's own character table and the
// result is used unchecked: number 28 on a stock game read address 8 at uni2.exe+0x30f6ad.
void RoomCharacter::HoldIncoming(void* record)
{
	Pick pick = ReadPick(record);
	const int asked = pick.character;

	if (RoomCharacterRule::Replace(pick, GameRoster::Numbers()))
	{
		WritePick(record, pick);
		LogMissing(asked, pick.character);
	}

	if (IsOwn(record) || IsOwnMatchSide(record))
		TellOwn(PickedCharacter(), pick.character);
}
