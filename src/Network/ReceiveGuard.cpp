#include "Network/ReceiveGuard.h"

#include "Core/logger.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"
#include "Network/GgpoInputPacket.h"
#include "Network/NetLog.h"

namespace {

using ReceiveFn = void(__fastcall*)(void* udp, void* edx, const uint8_t* packet, int size, const void* from);

GameHook<ReceiveFn> g_receiveHook("GGPO receive");
volatile LONG g_dropped = 0;
long g_reported = 0;

bool IsSafe(const uint8_t* packet, int size)
{
	if (size <= static_cast<int>(GameOffsets::kGgpoPacketTypeAt))
		return false;

	return packet[GameOffsets::kGgpoPacketTypeAt] != GameOffsets::kGgpoInputPacket ||
		GgpoInputPacket::IsWellFormed(packet, static_cast<size_t>(size));
}

void __fastcall HookedReceive(void* udp, void* edx, const uint8_t* packet, int size, const void* from)
{
	if (!IsSafe(packet, size))
	{
		InterlockedIncrement(&g_dropped);
		return;
	}

	g_receiveHook.Original()(udp, edx, packet, size, from);
}

}

bool ReceiveGuard::Install()
{
	const bool installed = g_receiveHook.InstallRva(GameOffsets::kFnGgpoReceive, &HookedReceive);

	LOG("ReceiveGuard: malformed GGPO packets are dropped: %s", installed ? "yes" : "NO");
	return installed;
}

void ReceiveGuard::OnFrame()
{
	const long dropped = Dropped();

	if (dropped == g_reported)
		return;

	g_reported = dropped;
	NetLog::Write("receive guard: dropped so far %ld malformed packet(s)", dropped);
}

long ReceiveGuard::Dropped()
{
	return g_dropped;
}
