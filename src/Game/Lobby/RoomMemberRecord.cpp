#include "Game/Lobby/RoomMemberRecord.h"

#include "Core/Config/Features.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Lobby/RoomCharacter.h"
#include "Game/Lobby/RoomStage.h"
#include "Hooks/GameHook.h"

#include <cstdio>

namespace {

typedef void(__thiscall* MemberRecordFn)(void* record, void* cursor, char extended);

GameHook<MemberRecordFn> g_writeHook("RoomMemberWrite");
GameHook<MemberRecordFn> g_readHook("RoomMemberRead");

bool g_stages = false;
char g_status[128] = "not installed";

int* StageField(void* record)
{
	return reinterpret_cast<int*>(static_cast<char*>(record) + GameOffsets::kRoomMemberStage);
}

void __fastcall HookedWrite(void* record, void* unused, void* cursor, char extended)
{
	// The room messages use the extended form; the short one is the player's own profile being saved.
	const RoomCharacter::Held character = extended != 0 ? RoomCharacter::HoldOutgoing(record) : RoomCharacter::Held();

	int* const field = StageField(record);
	const int stage = *field;

	if (g_stages)
		*field = RoomStage::Outgoing(stage);

	g_writeHook.Original()(record, cursor, extended);

	*field = stage;
	RoomCharacter::Release(record, character);
}

void __fastcall HookedRead(void* record, void* unused, void* cursor, char extended)
{
	g_readHook.Original()(record, cursor, extended);
	RoomCharacter::HoldIncoming(record);

	if (!g_stages)
		return;

	int* const field = StageField(record);
	*field = RoomStage::Incoming(*field);
}

bool InstallHook(GameHook<MemberRecordFn>& hook, uintptr_t rva, MemberRecordFn handler)
{
	void* const target = reinterpret_cast<void*>(CodeSignatures::Address(rva));

	if (!IsAddressInGameModule(reinterpret_cast<uintptr_t>(target)))
		return false;

	return hook.Install(target, handler);
}

}

bool RoomMemberRecord::Install()
{
	if (IsLive())
		return true;

	g_stages = Features::IsLoaded(FeatureCatalog::Id_Stages);

	const bool write = InstallHook(g_writeHook, GameOffsets::kFnRoomMemberWrite,
		reinterpret_cast<MemberRecordFn>(&HookedWrite));
	const bool read = InstallHook(g_readHook, GameOffsets::kFnRoomMemberRead,
		reinterpret_cast<MemberRecordFn>(&HookedRead));

	if (!write || !read)
	{
		sprintf_s(g_status, "the room member code is not where this game version expects it (write %d, read %d)",
			write, read);
		LOG("RoomMemberRecord: %s", g_status);
		return false;
	}

	sprintf_s(g_status, "on, stages %s", g_stages ? "checked" : "left alone");
	LOG("RoomMemberRecord: %s", g_status);
	return true;
}

bool RoomMemberRecord::IsLive()
{
	return g_writeHook.IsLive() && g_readHook.IsLive();
}

const char* RoomMemberRecord::StatusText()
{
	return g_status;
}
