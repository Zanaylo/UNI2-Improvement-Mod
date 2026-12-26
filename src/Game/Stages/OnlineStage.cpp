#include "Game/Stages/OnlineStage.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Stages/ExtraStages.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Stages/StageLibrary.h"
#include "Hooks/GameHook.h"

#include <Windows.h>

#include <cstdint>
#include <cstdio>

namespace {

int g_localPick = 0;
int g_sent = 0;
int g_received = 0;
int g_pendingFallback = 0;
int g_blanchFallback = 0;
bool g_forced = false;
bool g_shared = false;
uint8_t g_option = 0;

GameHook<void(*)()> g_blanchStageHook("BlanchStage");
void* g_blanchStageOriginal = nullptr;

char g_status[224] = "no added stage has had to be held back yet";

bool ReadStage(uintptr_t rva, int& out)
{
	uint32_t value = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), value))
		return false;

	out = static_cast<int>(value);

	return true;
}

bool WriteStage(uintptr_t rva, int value)
{
	return TryWriteDword(reinterpret_cast<void*>(RvaToAddress(rva)), static_cast<uint32_t>(value));
}

uintptr_t RecordStage(int side)
{
	return GameOffsets::kMatchRecords + side * GameOffsets::kMatchRecordStride +
		GameOffsets::kMatchRecordStage;
}

bool Online()
{
	uint8_t flag = 0;

	return TryReadMemory(&flag, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kOnlineMatchFlag)),
		sizeof(flag)) && flag != 0;
}

bool Added(int stage)
{
	return stage > 0 && !StageLibrary::IsGameStage(stage) && ExtraStages::RecordAt(stage) != 0;
}

void HoldOutgoing()
{
	const uintptr_t field = RecordStage(GameOffsets::kMatchRecordLocal);
	int stage = 0;

	if (!ReadStage(field, stage) || StageLibrary::IsGameStage(stage))
		return;

	WriteStage(field, StageLibrary::kStockStage);

	if (stage == g_sent)
		return;

	g_sent = stage;

	LOG("OnlineStage: stage %d is only on this machine, so the opponent is offered stage %d", stage,
		StageLibrary::kStockStage);
}

void HoldIncoming()
{
	const uintptr_t field = RecordStage(GameOffsets::kMatchRecordRemote);
	int stage = 0;

	if (!ReadStage(field, stage) || StageLibrary::IsGameStage(stage))
		return;

	WriteStage(field, StageLibrary::kStockStage);

	if (stage == g_received)
		return;

	g_received = stage;

	LOG("OnlineStage: the opponent asked for stage %d, which this game does not have, so it plays as "
		"stage %d", stage, StageLibrary::kStockStage);
}

void HoldPending()
{
	if (!Online())
		return;

	int stage = 0;

	if (!ReadStage(GameOffsets::kBgPendingNumber, stage) || stage <= 0 ||
		StageLibrary::IsGameStage(stage) || ExtraStages::RecordAt(stage) != 0)
	{
		return;
	}

	WriteStage(GameOffsets::kBgPendingNumber, StageLibrary::kStockStage);

	if (stage == g_pendingFallback)
		return;

	g_pendingFallback = stage;

	LOG("OnlineStage: pending online stage %d has no loaded record, so it plays as stage %d", stage,
		StageLibrary::kStockStage);
}

int __stdcall SanitizeBlanchStage(int stage)
{
	if (ExtraStages::RecordAt(stage) != 0)
		return stage;

	const int fallback = StageLibrary::kStockStage;
	WriteStage(GameOffsets::kBgPendingNumber, fallback);

	if (stage != g_blanchFallback)
	{
		g_blanchFallback = stage;
		LOG("OnlineStage: stage %d has no loaded record before BlanchStage, falling back to stage %d",
			stage, fallback);
	}

	return fallback;
}

// LTCG convention at 0x447cf0: ecx = stage, edx = p1Chara, [esp+4] = p2Chara (caller cleans 4 bytes).
__declspec(naked) void HookedBlanchStage()
{
	__asm
	{
		push edx
		push ecx
		call SanitizeBlanchStage
		mov ecx, eax
		pop edx
		jmp dword ptr [g_blanchStageOriginal]
	}
}

void Hold()
{
	void* const option = reinterpret_cast<void*>(RvaToAddress(GameOffsets::kStageSyncOption));
	const uint8_t separatePicks = GameOffsets::kStageSyncSeparate;

	if (!g_forced && !TryReadMemory(&g_option, option, sizeof(g_option)))
		return;

	g_forced = true;
	TryWriteMemory(option, &separatePicks, sizeof(separatePicks));
}

void Release()
{
	if (!g_forced)
		return;

	void* const option = reinterpret_cast<void*>(RvaToAddress(GameOffsets::kStageSyncOption));
	uint8_t now = 0;

	g_forced = false;
	g_localPick = 0;

	sprintf_s(g_status, "the stage you picked is one the game ships, so both sides see the same one");

	if (TryReadMemory(&now, option, sizeof(now)) && now == GameOffsets::kStageSyncSeparate)
		TryWriteMemory(option, &g_option, sizeof(g_option));
}

void ShowLocalStage(int pick)
{
	if (pick == 0)
	{
		Release();
		return;
	}

	Hold();
	WriteStage(GameOffsets::kStageLocalPick, pick);

	if (pick == g_localPick)
		return;

	g_localPick = pick;

	sprintf_s(g_status, "stage %d is added, so it stays on this screen and the opponent plays stage %d",
		pick, StageLibrary::kStockStage);

	LOG("OnlineStage: %s", g_status);
}

}

void OnlineStage::Install()
{
	if (g_blanchStageHook.IsLive())
		return;

	if (!g_blanchStageHook.CreateRva(GameOffsets::kFnBlanchStage, &HookedBlanchStage))
		return;

	g_blanchStageOriginal = reinterpret_cast<void*>(g_blanchStageHook.Original());
	g_blanchStageHook.SetEnabled(true);
}

void OnlineStage::OnFrame()
{
	if (!IsAddressInGameModule(RvaToAddress(GameOffsets::kMatchRecords)))
		return;

	HoldOutgoing();
	HoldIncoming();
	HoldPending();

	int pick = 0;

	if (!ReadStage(GameOffsets::kNetworkStagePick, pick))
		return;

	ShowLocalStage(!g_shared && Online() && Added(pick) ? pick : 0);
}

// With "separate stages" on, the battle load reads the local pick instead of the stage both players agreed on.
int OnlineStage::UseSharedStage(int stage)
{
	const int playable = stage > 0 && !StageLibrary::IsGameStage(stage) && ExtraStages::RecordAt(stage) == 0
		? StageLibrary::kStockStage
		: stage;

	g_shared = true;
	Release();
	WriteStage(GameOffsets::kStageLocalPick, playable);
	return playable;
}

void OnlineStage::ReleaseSharedStage()
{
	g_shared = false;
}

const char* OnlineStage::StatusText()
{
	return g_status;
}
