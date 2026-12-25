#include "Network/MatchConnectSpeed.h"

#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"
#include "Network/BulkRle.h"
#include "Network/ModChannel.h"
#include "Network/ModPresence.h"
#include "Network/NetLog.h"
#include "Network/Steam/SteamNetwork.h"

#include <Windows.h>

#include <cstring>

namespace {

constexpr uint16_t kFastProfileVersion = 1;
constexpr uint8_t kMsgProbe = 1;
constexpr uint8_t kMsgData = 2;
constexpr uint8_t kMsgAck = 3;

constexpr DWORD kFastProfileTtlMs = 8000;
constexpr DWORD kProbeTtlMs = 3000;
constexpr DWORD kMutexTimeoutMs = 100;
constexpr DWORD kPostCommitGuardMs = 5000;
constexpr DWORD kFastSendGraceMs = 1200;

constexpr uint16_t kVanillaProbeInterval = 10;
constexpr uint16_t kFastProbeInterval = 45;
constexpr uint16_t kVanillaChunkSize = 0x400;
constexpr uint16_t kFastChunkSize = 0x1000;
constexpr int kMaxChannel0PacketBytes = 0x1400;

#pragma pack(push, 1)
struct ProbePacket
{
	ModChannel::Header header;
	uint8_t msgType;
	uint8_t reserved0;
	uint16_t sendSeq;
	uint32_t reserved1;
};

struct DataHeader
{
	ModChannel::Header header;
	uint8_t msgType;
	uint8_t chunkIndex;
	uint8_t chunkCount;
	uint8_t flags;
	uint16_t seq;
	uint16_t payloadLen;
	uint32_t rawSize;
	uint32_t rawCrc32;
};

struct AckPacket
{
	ModChannel::Header header;
	uint8_t msgType;
	uint8_t reserved0;
	uint16_t recvSeq;
	uint32_t rawCrc32;
};
#pragma pack(pop)

static_assert(sizeof(DataHeader) + BulkRle::kMaxChunkPayload <= ModChannel::kMaxBytes,
	"Fast profile data packet exceeds ModChannel::kMaxBytes");

struct ImmediatePatch
{
	uintptr_t siteRva;
	const char* name;
	uintptr_t operandOffset;
	uint32_t vanillaValue;
	uint32_t patchedValue;
	bool applied;
};

ImmediatePatch g_patches[] = {
	{ GameOffsets::kSiteGgpoSyncRetry, "GgpoSyncRetry", 1, 0x7d0u, 0x190u, false },
	{ GameOffsets::kSiteRankCase7Timeout, "RankCase7Timeout", 6, 0x258u, 0x708u, false },
	{ GameOffsets::kSiteRankCase9Timeout, "RankCase9Timeout", 6, 0x258u, 0x708u, false },
	{ GameOffsets::kSiteLobbyBulkTimeout, "LobbyBulkTimeout", 6, 0x4b0u, 0x708u, false },
	{ GameOffsets::kSiteRankBattleNoSync, "RankBattleNoSync", 1, 0x168u, 0x3c0u, false },
	{ GameOffsets::kSiteSigPingTimeoutA, "SigPingTimeoutA", 2, 0x12cu, 0x258u, false },
	{ GameOffsets::kSiteSigPingTimeoutB, "SigPingTimeoutB", 2, 0x12cu, 0x258u, false },
	{ GameOffsets::kSiteSigPingSlotTimeoutA, "SigPingSlotTimeoutA", 7, 0x12cu, 0x258u, false },
	{ GameOffsets::kSiteSigPingSlotTimeoutB, "SigPingSlotTimeoutB", 7, 0x12cu, 0x258u, false },
};

constexpr int kPatchCount = static_cast<int>(sizeof(g_patches) / sizeof(g_patches[0]));

using BulkSendChunk_t = void(__cdecl*)();
using BulkRecvAck_t = uint32_t(__stdcall*)(int);
using SendP2PPacketCh0_t = int(__stdcall*)(const void*, const void*, int, uint32_t);
using MatchmakingTick_t = void(__cdecl*)();

GameHook<BulkSendChunk_t> g_sendChunkHook("BulkSendChunk");
GameHook<BulkRecvAck_t> g_recvAckHook("BulkRecvAck");
GameHook<SendP2PPacketCh0_t> g_sendCh0Hook("SendP2PPacketCh0");
GameHook<MatchmakingTick_t> g_matchmakingTickHook("MatchmakingFrameTick");

bool g_installed = false;
volatile LONG g_fastConnectEnabled = 0;
volatile LONG g_standbyLagFixEnabled = 0;

volatile LONG g_fastSendCount = 0;
volatile LONG g_fastRecvCount = 0;
volatile LONG g_vanillaTrimCount = 0;
volatile LONG g_reliableChunkCount = 0;
volatile LONG g_standbySkipCount = 0;
uint32_t g_lastCompressedBytes = 0;
uint32_t g_lastRawBytes = 0;

thread_local bool t_bulkReliableSend = false;

uint64_t g_probedPeer = 0;
uint16_t g_probedSeq = 0;
uint64_t g_peerRespondedMod = 0;

uint64_t g_sentFastPeer = 0;
uint16_t g_sentFastSeq = 0;
uint32_t g_sentFastCrc = 0;
DWORD g_sentFastAt = 0;

uint64_t g_committedRecvPeer = 0;
uint16_t g_committedRecvSeq = 0;
uint32_t g_committedRecvSize = 0;
DWORD g_committedRecvAt = 0;
int32_t g_lastLoggedRecvState = 0;

BulkRle::Reassembler g_reassembler;
uint8_t g_sendSnapshot[BulkRle::kMaxRawBytes] = {};
uint8_t g_sendEncoded[BulkRle::kMaxEncodedBytes] = {};
uint8_t g_recvDecoded[BulkRle::kMaxRawBytes] = {};

template <typename T>
bool ReadGame(uintptr_t rva, T& out)
{
	const uintptr_t addr = RvaToAddress(rva);
	return IsAddressInGameModule(addr) && TryReadMemory(&out, reinterpret_cast<const void*>(addr), sizeof(T));
}

template <typename T>
bool WriteGame(uintptr_t rva, T value)
{
	const uintptr_t addr = RvaToAddress(rva);
	return IsAddressInGameModule(addr) && TryWriteMemory(reinterpret_cast<void*>(addr), &value, sizeof(T));
}

uint64_t ActiveBulkPeer()
{
	uint64_t targetPeer = 0;

	if (ReadGame(GameOffsets::kBulkTargetPeerId, targetPeer) && targetPeer != 0)
		return targetPeer;

	return 0;
}

bool MatchesActiveBulkPeer(uint64_t from)
{
	if (from == 0)
		return false;

	const uint64_t targetPeer = ActiveBulkPeer();
	return targetPeer != 0 && targetPeer == from;
}

bool KnownUnmoddedRoomPeer(uint64_t peer)
{
	if (!ModPresence::InRoom())
		return false;

	const int count = ModPresence::RoomSize();
	for (int i = 0; i < count; ++i)
	{
		ModPresence::Member member = {};
		if (ModPresence::MemberAt(i, member) && member.id == peer)
			return !member.hasMod;
	}

	return false;
}

void ApplyCodePatches(bool enable)
{
	int active = 0;

	for (ImmediatePatch& patch : g_patches)
	{
		const uintptr_t site = CodeSignatures::Address(patch.siteRva);

		if (!IsAddressInGameModule(site))
			continue;

		uint8_t* const operand = reinterpret_cast<uint8_t*>(site + patch.operandOffset);
		uint32_t current = 0;

		if (!TryReadMemory(&current, operand, sizeof(current)))
			continue;

		const uint32_t wanted = enable ? patch.patchedValue : patch.vanillaValue;
		const uint32_t expected = enable ? patch.vanillaValue : patch.patchedValue;

		if (current == wanted)
		{
			patch.applied = enable;
			if (enable)
				++active;
			continue;
		}

		if (current != expected)
			continue;

		if (WriteCodeBytes(operand, &wanted, sizeof(wanted)))
		{
			patch.applied = enable;
			if (enable)
				++active;
		}
	}

	LOG("MatchConnectSpeed: timeout/sync patches %s (%d of %d active)", enable ? "enabled" : "restored", active,
		kPatchCount);
}

void UpdateProbeInterval(bool fast)
{
	uint16_t interval = 0;

	if (!ReadGame(GameOffsets::kBulkProbeInterval, interval))
		return;

	if (fast && interval == kVanillaProbeInterval)
		WriteGame(GameOffsets::kBulkProbeInterval, kFastProbeInterval);
	else if (!fast && interval == kFastProbeInterval)
		WriteGame(GameOffsets::kBulkProbeInterval, kVanillaProbeInterval);
}

void SendProbe(uint64_t peer, uint16_t seq)
{
	ProbePacket packet = {};
	packet.header.magic = ModChannel::kMagic;
	packet.header.version = kFastProfileVersion;
	packet.header.kind = ModChannel::kKindFastProfile;
	packet.msgType = kMsgProbe;
	packet.sendSeq = seq;

	if (ModChannel::SendDirectTo(peer, &packet, sizeof(packet), kProbeTtlMs, "fast profile probe"))
	{
		g_probedPeer = peer;
		g_probedSeq = seq;
	}
}

void SendAck(uint64_t peer, uint16_t seq, uint32_t rawCrc32)
{
	AckPacket packet = {};
	packet.header.magic = ModChannel::kMagic;
	packet.header.version = kFastProfileVersion;
	packet.header.kind = ModChannel::kKindFastProfile;
	packet.msgType = kMsgAck;
	packet.recvSeq = seq;
	packet.rawCrc32 = rawCrc32;

	ModChannel::SendDirectTo(peer, &packet, sizeof(packet), kFastProfileTtlMs, "fast profile ack");
}

bool SendFastProfileTo(uint64_t peer, uint16_t seq)
{
	if (peer == 0 || !SteamNetwork::IsReady())
		return false;

	HANDLE bulkMutex = nullptr;

	if (!ReadGame(GameOffsets::kBulkMutex, bulkMutex) || bulkMutex == nullptr)
		return false;

	const DWORD wait = WaitForSingleObject(bulkMutex, 0);

	if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
		return false;

	int32_t sendState = 0;
	uint16_t sendSeq = 0;
	uint32_t sendBuf = 0;
	uint32_t sendTotal = 0;
	uint32_t part1Len = 0;
	uint32_t part2Len = 0;
	uint32_t packedFlag = 0;
	size_t rawSize = 0;
	bool ready = false;

	if (ReadGame(GameOffsets::kBulkSendState, sendState) &&
		ReadGame(GameOffsets::kBulkSendSeq, sendSeq) &&
		ReadGame(GameOffsets::kBulkSendBuf, sendBuf) &&
		ReadGame(GameOffsets::kBulkSendTotal, sendTotal) &&
		ReadGame(GameOffsets::kProfilePart1Len, part1Len) &&
		ReadGame(GameOffsets::kProfilePart2Len, part2Len) &&
		ReadGame(GameOffsets::kProfilePackedFlag, packedFlag) &&
		sendState == 1 &&
		sendSeq == seq &&
		packedFlag == 1 &&
		sendBuf == static_cast<uint32_t>(RvaToAddress(GameOffsets::kBulkSendBuffer)) &&
		MatchesActiveBulkPeer(peer))
	{
		rawSize = BulkRle::ComputeTrimmedSize(part1Len, part2Len, packedFlag, sendTotal);

		if (rawSize > 0 && rawSize <= BulkRle::kMaxRawBytes &&
			TryReadMemory(g_sendSnapshot, reinterpret_cast<const void*>(static_cast<uintptr_t>(sendBuf)), rawSize))
		{
			ready = true;
		}
	}

	ReleaseMutex(bulkMutex);

	if (!ready)
		return false;

	size_t encodedLen = 0;

	if (!BulkRle::Encode(g_sendSnapshot, rawSize, g_sendEncoded, sizeof(g_sendEncoded), encodedLen) || encodedLen == 0)
		return false;

	const uint32_t rawCrc = BulkRle::Crc32(g_sendSnapshot, rawSize);
	const size_t chunkCount = (encodedLen + BulkRle::kMaxChunkPayload - 1) / BulkRle::kMaxChunkPayload;

	if (chunkCount == 0 || chunkCount > static_cast<size_t>(BulkRle::kMaxChunks))
		return false;

	uint8_t packet[ModChannel::kMaxBytes] = {};

	for (size_t i = 0; i < chunkCount; ++i)
	{
		const size_t offset = i * BulkRle::kMaxChunkPayload;
		const size_t payloadLen = (encodedLen - offset < BulkRle::kMaxChunkPayload)
			? (encodedLen - offset)
			: BulkRle::kMaxChunkPayload;

		DataHeader hdr = {};
		hdr.header.magic = ModChannel::kMagic;
		hdr.header.version = kFastProfileVersion;
		hdr.header.kind = ModChannel::kKindFastProfile;
		hdr.msgType = kMsgData;
		hdr.chunkIndex = static_cast<uint8_t>(i);
		hdr.chunkCount = static_cast<uint8_t>(chunkCount);
		hdr.seq = seq;
		hdr.payloadLen = static_cast<uint16_t>(payloadLen);
		hdr.rawSize = static_cast<uint32_t>(rawSize);
		hdr.rawCrc32 = rawCrc;

		memcpy(packet, &hdr, sizeof(hdr));
		memcpy(packet + sizeof(hdr), g_sendEncoded + offset, payloadLen);

		if (!ModChannel::SendDirectTo(peer, packet, static_cast<int>(sizeof(hdr) + payloadLen), kFastProfileTtlMs,
			"fast profile"))
		{
			return false;
		}
	}

	g_sentFastPeer = peer;
	g_sentFastSeq = seq;
	g_sentFastCrc = rawCrc;
	g_sentFastAt = GetTickCount();
	g_lastCompressedBytes = static_cast<uint32_t>(encodedLen);
	g_lastRawBytes = static_cast<uint32_t>(rawSize);

	NetLog::Write("fast connect: queued RLE profile to %llu (%u -> %u B in %u chunk(s), seq %u)",
		static_cast<unsigned long long>(peer), static_cast<unsigned>(rawSize), static_cast<unsigned>(encodedLen),
		static_cast<unsigned>(chunkCount), static_cast<unsigned>(seq));
	return true;
}

void MaybeReplyFastProfile(uint64_t from)
{
	int32_t sendState = 0;
	uint16_t sendSeq = 0;
	uint32_t packedFlag = 0;

	if (!ReadGame(GameOffsets::kBulkSendState, sendState) || sendState != 1)
		return;

	if (!ReadGame(GameOffsets::kBulkSendSeq, sendSeq) ||
		!ReadGame(GameOffsets::kProfilePackedFlag, packedFlag) || packedFlag != 1)
	{
		return;
	}

	if (g_sentFastPeer == from && g_sentFastSeq == sendSeq)
		return;

	SendFastProfileTo(from, sendSeq);
}

void CommitReceivedProfile(uint64_t from, uint16_t seq, uint32_t rawCrc32, const uint8_t* decoded, size_t decodedLen)
{
	HANDLE bulkMutex = nullptr;

	if (!ReadGame(GameOffsets::kBulkMutex, bulkMutex) || bulkMutex == nullptr)
		return;

	const DWORD wait = WaitForSingleObject(bulkMutex, kMutexTimeoutMs);

	if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
		return;

	int32_t recvState = 0;
	uint16_t recvSeq = 0;
	uint32_t recvBuf = 0;
	uint32_t recvCap = 0;
	bool committed = false;

	if (ReadGame(GameOffsets::kBulkRecvState, recvState) &&
		ReadGame(GameOffsets::kBulkRecvSeq, recvSeq) &&
		ReadGame(GameOffsets::kBulkRecvBuf, recvBuf) &&
		ReadGame(GameOffsets::kBulkRecvCap, recvCap) &&
		recvState == 1 &&
		recvSeq == seq &&
		recvBuf == static_cast<uint32_t>(RvaToAddress(GameOffsets::kBulkRecvBuffer)) &&
		decodedLen > 0 &&
		decodedLen <= recvCap &&
		decodedLen <= BulkRle::kMaxRawBytes &&
		MatchesActiveBulkPeer(from))
	{
		if (TryWriteMemory(reinterpret_cast<void*>(static_cast<uintptr_t>(recvBuf)), decoded, decodedLen))
		{
			WriteGame(GameOffsets::kBulkRecvTotal, static_cast<uint32_t>(decodedLen));
			WriteGame(GameOffsets::kBulkRecvOffset, static_cast<uint32_t>(decodedLen));
			WriteGame(GameOffsets::kBulkRecvState, static_cast<int32_t>(-1));
			committed = true;
		}
	}

	ReleaseMutex(bulkMutex);

	if (!committed)
		return;

	InterlockedIncrement(&g_fastRecvCount);
	g_committedRecvPeer = from;
	g_committedRecvSeq = seq;
	g_committedRecvSize = static_cast<uint32_t>(decodedLen);
	g_committedRecvAt = GetTickCount();
	g_lastLoggedRecvState = -1;
	g_lastRawBytes = static_cast<uint32_t>(decodedLen);
	g_lastCompressedBytes = static_cast<uint32_t>(g_reassembler.EncodedBytes());
	SendAck(from, seq, rawCrc32);

	NetLog::Write("fast connect: received RLE profile from %llu (%u -> %u B, seq %u)",
		static_cast<unsigned long long>(from), static_cast<unsigned>(g_lastCompressedBytes),
		static_cast<unsigned>(decodedLen), static_cast<unsigned>(seq));
}

// High-ping vanilla chunk 0 can arrive after our fast RLE commit and flip recvState back to 1.
void GuardPostCommitRecv()
{
	if (g_committedRecvPeer == 0 || g_committedRecvSize == 0)
		return;

	const DWORD now = GetTickCount();
	if (now - g_committedRecvAt >= kPostCommitGuardMs || !MatchesActiveBulkPeer(g_committedRecvPeer))
	{
		g_committedRecvPeer = 0;
		g_committedRecvSize = 0;
		return;
	}

	int32_t recvState = 0;
	uint16_t recvSeq = 0;
	uint32_t recvOffset = 0;
	uint32_t recvTotal = 0;
	if (!ReadGame(GameOffsets::kBulkRecvState, recvState) || !ReadGame(GameOffsets::kBulkRecvSeq, recvSeq))
		return;

	ReadGame(GameOffsets::kBulkRecvOffset, recvOffset);
	ReadGame(GameOffsets::kBulkRecvTotal, recvTotal);

	if (recvState != g_lastLoggedRecvState)
	{
		NetLog::Write("fast connect: post-commit recvState %d -> %d (seq %u, offset %u/%u, +%lu ms)",
			g_lastLoggedRecvState, recvState, static_cast<unsigned>(recvSeq), static_cast<unsigned>(recvOffset),
			static_cast<unsigned>(recvTotal), static_cast<unsigned long>(now - g_committedRecvAt));
		g_lastLoggedRecvState = recvState;
	}

	if (recvState != 1 || recvSeq != g_committedRecvSeq)
		return;

	HANDLE bulkMutex = nullptr;
	if (!ReadGame(GameOffsets::kBulkMutex, bulkMutex) || bulkMutex == nullptr)
		return;

	const DWORD wait = WaitForSingleObject(bulkMutex, 0);
	if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
		return;

	uint32_t recvBuf = 0;
	uint32_t recvCap = 0;
	bool healed = false;
	if (ReadGame(GameOffsets::kBulkRecvState, recvState) &&
		ReadGame(GameOffsets::kBulkRecvSeq, recvSeq) &&
		ReadGame(GameOffsets::kBulkRecvBuf, recvBuf) &&
		ReadGame(GameOffsets::kBulkRecvCap, recvCap) &&
		recvState == 1 &&
		recvSeq == g_committedRecvSeq &&
		recvBuf == static_cast<uint32_t>(RvaToAddress(GameOffsets::kBulkRecvBuffer)) &&
		g_committedRecvSize <= recvCap &&
		TryWriteMemory(reinterpret_cast<void*>(static_cast<uintptr_t>(recvBuf)), g_recvDecoded, g_committedRecvSize))
	{
		WriteGame(GameOffsets::kBulkRecvTotal, g_committedRecvSize);
		WriteGame(GameOffsets::kBulkRecvOffset, g_committedRecvSize);
		WriteGame(GameOffsets::kBulkRecvState, static_cast<int32_t>(-1));
		healed = true;
	}

	ReleaseMutex(bulkMutex);

	if (healed)
	{
		g_lastLoggedRecvState = -1;
		NetLog::Write("fast connect: healed vanilla recvState reset after RLE commit (seq %u)",
			static_cast<unsigned>(g_committedRecvSeq));
	}
}

void HandleFastProfile(const uint8_t* data, int size, uint64_t from)
{
	if (!g_installed || g_fastConnectEnabled == 0 || data == nullptr || from == 0)
		return;

	if (size < static_cast<int>(sizeof(ModChannel::Header)) + 1)
		return;

	ModChannel::Header ch = {};
	memcpy(&ch, data, sizeof(ch));

	if (ch.magic != ModChannel::kMagic || ch.kind != ModChannel::kKindFastProfile || ch.version != kFastProfileVersion)
		return;

	if (!MatchesActiveBulkPeer(from))
		return;

	const uint8_t msgType = data[sizeof(ModChannel::Header)];

	if (msgType == kMsgProbe)
	{
		if (size != static_cast<int>(sizeof(ProbePacket)))
			return;

		g_peerRespondedMod = from;
		MaybeReplyFastProfile(from);
		return;
	}

	if (msgType == kMsgData)
	{
		if (size <= static_cast<int>(sizeof(DataHeader)))
			return;

		DataHeader hdr = {};
		memcpy(&hdr, data, sizeof(hdr));

		if (hdr.payloadLen == 0 || hdr.payloadLen > BulkRle::kMaxChunkPayload)
			return;

		if (size != static_cast<int>(sizeof(DataHeader)) + static_cast<int>(hdr.payloadLen))
			return;

		if (hdr.rawSize == 0 || hdr.rawSize > BulkRle::kMaxRawBytes)
			return;

		g_peerRespondedMod = from;
		MaybeReplyFastProfile(from);

		int32_t recvState = 0;
		uint16_t recvSeq = 0;

		if (!ReadGame(GameOffsets::kBulkRecvState, recvState) || recvState != 1 ||
			!ReadGame(GameOffsets::kBulkRecvSeq, recvSeq) || recvSeq != hdr.seq)
		{
			return;
		}

		const uint8_t* const payload = data + sizeof(DataHeader);
		const BulkRle::Reassembler::Status status = g_reassembler.AddChunk(from, hdr.seq, hdr.chunkIndex,
			hdr.chunkCount, hdr.rawSize, hdr.rawCrc32, payload, hdr.payloadLen);

		if (status != BulkRle::Reassembler::Status_Complete)
			return;

		size_t decodedLen = 0;

		if (!g_reassembler.DecodeAndVerify(g_recvDecoded, sizeof(g_recvDecoded), decodedLen))
		{
			NetLog::Write("fast connect: rejected invalid RLE profile from %llu (seq %u)",
				static_cast<unsigned long long>(from), static_cast<unsigned>(hdr.seq));
			g_reassembler.Reset();
			return;
		}

		CommitReceivedProfile(from, hdr.seq, hdr.rawCrc32, g_recvDecoded, decodedLen);
		g_reassembler.Reset();
		return;
	}

	if (msgType == kMsgAck)
	{
		if (size != static_cast<int>(sizeof(AckPacket)))
			return;

		AckPacket ack = {};
		memcpy(&ack, data, sizeof(ack));

		if (from != g_sentFastPeer || ack.recvSeq != g_sentFastSeq || ack.rawCrc32 != g_sentFastCrc)
			return;

		HANDLE bulkMutex = nullptr;

		if (!ReadGame(GameOffsets::kBulkMutex, bulkMutex) || bulkMutex == nullptr)
			return;

		const DWORD wait = WaitForSingleObject(bulkMutex, kMutexTimeoutMs);

		if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
			return;

		int32_t sendState = 0;
		uint16_t sendSeq = 0;
		uint32_t sendTotal = 0;
		bool finished = false;

		if (ReadGame(GameOffsets::kBulkSendState, sendState) &&
			ReadGame(GameOffsets::kBulkSendSeq, sendSeq) &&
			ReadGame(GameOffsets::kBulkSendTotal, sendTotal) &&
			sendState == 1 &&
			sendSeq == ack.recvSeq)
		{
			WriteGame(GameOffsets::kBulkSendOffset, sendTotal);
			WriteGame(GameOffsets::kBulkSendState, static_cast<int32_t>(-1));
			finished = true;
		}

		ReleaseMutex(bulkMutex);

		if (finished)
		{
			InterlockedIncrement(&g_fastSendCount);
			NetLog::Write("fast connect: peer %llu acknowledged RLE profile (seq %u)",
				static_cast<unsigned long long>(from), static_cast<unsigned>(ack.recvSeq));
		}
	}
}

void __cdecl DetourBulkSendChunk()
{
	if (g_fastConnectEnabled == 0)
	{
		g_sendChunkHook.Original()();
		return;
	}

	uint32_t offset = 0;
	uint32_t total = 0;
	uint32_t buf = 0;

	if (ReadGame(GameOffsets::kBulkSendOffset, offset) &&
		ReadGame(GameOffsets::kBulkSendTotal, total) &&
		ReadGame(GameOffsets::kBulkSendBuf, buf) &&
		offset == 0 &&
		buf == static_cast<uint32_t>(RvaToAddress(GameOffsets::kBulkSendBuffer)))
	{
		uint16_t sendSeq = 0;
		uint32_t packed = 0;
		const uint64_t peer = ActiveBulkPeer();

		if (peer != 0 &&
			ReadGame(GameOffsets::kBulkSendSeq, sendSeq) &&
			ReadGame(GameOffsets::kProfilePackedFlag, packed) &&
			packed == 1 &&
			(ModPresence::PeerHasMod(peer) || g_peerRespondedMod == peer))
		{
			if (g_sentFastPeer != peer || g_sentFastSeq != sendSeq)
				SendFastProfileTo(peer, sendSeq);

			if (g_sentFastPeer == peer && g_sentFastSeq == sendSeq &&
				GetTickCount() - g_sentFastAt < kFastSendGraceMs)
			{
				return;
			}
		}

		if (total == BulkRle::kMaxRawBytes)
		{
			uint32_t part1 = 0;
			uint32_t part2 = 0;

			if (ReadGame(GameOffsets::kProfilePart1Len, part1) &&
				ReadGame(GameOffsets::kProfilePart2Len, part2) &&
				ReadGame(GameOffsets::kProfilePackedFlag, packed))
			{
				const size_t trimmed = BulkRle::ComputeTrimmedSize(part1, part2, packed, total);

				if (trimmed < total)
				{
					WriteGame(GameOffsets::kBulkSendTotal, static_cast<uint32_t>(trimmed));
					InterlockedIncrement(&g_vanillaTrimCount);
					NetLog::Write("fast connect: trimmed bulk transfer %u -> %u B", static_cast<unsigned>(total),
						static_cast<unsigned>(trimmed));
				}
			}
		}
	}

	const bool canSendReliable = g_sendCh0Hook.IsLive() && SteamNetwork::IsReady();

	if (canSendReliable)
	{
		uint16_t chunkSize = 0;

		if (ReadGame(GameOffsets::kBulkChunkSize, chunkSize) && chunkSize == kVanillaChunkSize)
			WriteGame(GameOffsets::kBulkChunkSize, kFastChunkSize);
	}

	t_bulkReliableSend = canSendReliable;
	g_sendChunkHook.Original()();
	t_bulkReliableSend = false;
}

int __stdcall DetourSendP2PPacketCh0(const void* peerStruct, const void* buf, int len, uint32_t port)
{
	if (t_bulkReliableSend && peerStruct != nullptr && buf != nullptr && len > 0 && len <= kMaxChannel0PacketBytes)
	{
		uint64_t steamId = 0;

		if (TryReadMemory(&steamId, peerStruct, sizeof(steamId)) && steamId != 0 &&
			SteamNetwork::SendReliableOnChannel(steamId, buf, len, 0))
		{
			InterlockedIncrement(&g_reliableChunkCount);
			return 0;
		}
	}

	return g_sendCh0Hook.Original()(peerStruct, buf, len, port);
}

uint32_t __stdcall DetourBulkRecvAck(int packetState)
{
	const uint32_t result = g_recvAckHook.Original()(packetState);

	if (g_fastConnectEnabled != 0)
	{
		uint16_t interval = kFastProbeInterval;

		if (ReadGame(GameOffsets::kBulkProbeInterval, interval) && interval < kFastProbeInterval)
		{
			interval = kFastProbeInterval;
			WriteGame(GameOffsets::kBulkProbeInterval, interval);
		}

		WriteGame(GameOffsets::kBulkProbeTimer, interval);
	}

	return result;
}

void __cdecl DetourMatchmakingFrameTick()
{
	if (g_standbyLagFixEnabled != 0)
	{
		uint8_t standby = 0;

		if (ReadGame(GameOffsets::kTrainingStandbyFlag, standby) && standby != 0)
		{
			HANDLE mutex = nullptr;

			if (ReadGame(GameOffsets::kMatchmakingMutex, mutex) && mutex != nullptr)
			{
				const DWORD wait = WaitForSingleObject(mutex, 0);

				if (wait == WAIT_TIMEOUT)
				{
					InterlockedIncrement(&g_standbySkipCount);
					return;
				}

				if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED)
				{
					g_matchmakingTickHook.Original()();
					ReleaseMutex(mutex);
					return;
				}
			}
		}
	}

	g_matchmakingTickHook.Original()();
}

}

bool MatchConnectSpeed::Install()
{
	if (g_installed)
		return true;

	if (!IsMeasuredGameBuild())
	{
		LOG("MatchConnectSpeed: unsupported game build, left alone");
		return false;
	}

	const bool sendChunkOk = g_sendChunkHook.InstallRva(GameOffsets::kFnBulkSendChunk, &DetourBulkSendChunk);
	const bool recvAckOk = g_recvAckHook.InstallRva(GameOffsets::kFnBulkRecvAck, &DetourBulkRecvAck);
	const bool sendCh0Ok = g_sendCh0Hook.InstallRva(GameOffsets::kFnSendP2PPacketCh0, &DetourSendP2PPacketCh0);
	const bool tickOk = g_matchmakingTickHook.InstallRva(GameOffsets::kFnMatchmakingFrameTick,
		&DetourMatchmakingFrameTick);

	ModChannel::Register(ModChannel::kKindFastProfile, &HandleFastProfile);

	g_installed = true;
	SetFastConnectEnabled(g_modVals.fastMatchConnect);
	SetStandbyLagFixEnabled(g_modVals.standbyLagFix);

	LOG("MatchConnectSpeed: installed (hooks send=%d ack=%d ch0=%d tick=%d, fastConnect=%d, standbyLagFix=%d)",
		sendChunkOk ? 1 : 0, recvAckOk ? 1 : 0, sendCh0Ok ? 1 : 0, tickOk ? 1 : 0,
		g_modVals.fastMatchConnect ? 1 : 0, g_modVals.standbyLagFix ? 1 : 0);
	return sendChunkOk || recvAckOk || sendCh0Ok || tickOk;
}

void MatchConnectSpeed::OnFrame()
{
	if (!g_installed || g_fastConnectEnabled == 0)
		return;

	UpdateProbeInterval(true);
	GuardPostCommitRecv();

	int32_t sendState = 0;

	if (!ReadGame(GameOffsets::kBulkSendState, sendState))
		return;

	if (sendState != 1)
	{
		if (sendState == 0)
		{
			g_probedPeer = 0;
			g_peerRespondedMod = 0;
		}
		return;
	}

	uint16_t sendSeq = 0;
	uint32_t packedFlag = 0;

	if (!ReadGame(GameOffsets::kBulkSendSeq, sendSeq) ||
		!ReadGame(GameOffsets::kProfilePackedFlag, packedFlag) || packedFlag != 1)
	{
		return;
	}

	const uint64_t peer = ActiveBulkPeer();

	if (peer == 0)
		return;

	if (g_sentFastPeer == peer && g_sentFastSeq == sendSeq)
		return;

	if (ModPresence::PeerHasMod(peer) || g_peerRespondedMod == peer)
	{
		SendFastProfileTo(peer, sendSeq);
		return;
	}

	if (KnownUnmoddedRoomPeer(peer))
		return;

	if (g_probedPeer != peer || g_probedSeq != sendSeq)
		SendProbe(peer, sendSeq);
}

void MatchConnectSpeed::SetFastConnectEnabled(bool enabled)
{
	InterlockedExchange(&g_fastConnectEnabled, enabled ? 1 : 0);

	if (!g_installed)
		return;

	ApplyCodePatches(enabled);
	UpdateProbeInterval(enabled);
}

void MatchConnectSpeed::SetStandbyLagFixEnabled(bool enabled)
{
	InterlockedExchange(&g_standbyLagFixEnabled, enabled ? 1 : 0);
}

MatchConnectSpeed::Stats MatchConnectSpeed::GetStats()
{
	Stats stats = {};
	stats.installed = g_installed;
	stats.fastConnectEnabled = g_fastConnectEnabled != 0;
	stats.standbyLagFixEnabled = g_standbyLagFixEnabled != 0;
	stats.patchesTotal = kPatchCount;

	for (const ImmediatePatch& patch : g_patches)
		stats.patchesApplied += patch.applied ? 1 : 0;

	stats.fastSendCount = g_fastSendCount;
	stats.fastRecvCount = g_fastRecvCount;
	stats.vanillaTrimCount = g_vanillaTrimCount;
	stats.reliableChunkCount = g_reliableChunkCount;
	stats.standbySkipCount = g_standbySkipCount;
	stats.lastCompressedBytes = g_lastCompressedBytes;
	stats.lastRawBytes = g_lastRawBytes;
	return stats;
}
