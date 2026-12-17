#include "Game/Lobby/RoomStage.h"

#include "Core/logger.h"
#include "Game/Lobby/RoomMemberRecord.h"
#include "Game/Stages/ExtraStages.h"
#include "Game/Stages/StageLibrary.h"
#include "Network/NetLog.h"

#include <Windows.h>

#include <cstdio>

namespace {

volatile long g_heldOutgoing = 0;
volatile long g_heldIncoming = 0;
int g_lastOutgoing = 0;
int g_lastIncoming = 0;

volatile long g_writes = 0;
volatile long g_reads = 0;

char g_status[192] = "";

void NoteFirst(volatile long& calls, const char* what, int stage)
{
	if (InterlockedIncrement(&calls) != 1)
		return;

	LOG("RoomStage: first room member record %s, stage %d", what, stage);
	NetLog::Write("RoomStage: first room member record %s, stage %d", what, stage);
}

bool Shareable(int stage)
{
	return StageLibrary::IsGameStage(stage);
}

bool Loadable(int stage)
{
	return StageLibrary::IsGameStage(stage) || ExtraStages::RecordAt(stage) != 0;
}

void Report(const char* format, int stage, int& last)
{
	if (stage == last)
		return;

	last = stage;
	LOG(format, stage, StageLibrary::kStockStage);
	NetLog::Write(format, stage, StageLibrary::kStockStage);
}

}

int RoomStage::Outgoing(int stage)
{
	NoteFirst(g_writes, "sent", stage);

	if (Shareable(stage))
		return stage;

	InterlockedIncrement(&g_heldOutgoing);
	Report("RoomStage: stage %d is only on this machine, so the room is told stage %d", stage, g_lastOutgoing);
	return StageLibrary::kStockStage;
}

int RoomStage::Incoming(int stage)
{
	NoteFirst(g_reads, "received", stage);

	if (Loadable(stage))
		return stage;

	InterlockedIncrement(&g_heldIncoming);
	Report("RoomStage: a room member asked for stage %d, which this game does not have, so it is stage %d",
		stage, g_lastIncoming);
	return StageLibrary::kStockStage;
}

const char* RoomStage::StatusText()
{
	if (!RoomMemberRecord::IsLive())
		return RoomMemberRecord::StatusText();

	sprintf_s(g_status, "on, %ld added stage%s held back from the room, %ld unknown stage%s from it replaced",
		g_heldOutgoing, g_heldOutgoing == 1 ? "" : "s", g_heldIncoming, g_heldIncoming == 1 ? "" : "s");
	return g_status;
}
