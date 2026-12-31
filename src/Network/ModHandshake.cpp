#include "Network/ModHandshake.h"

#include "Core/info.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Patches/PatchDigestCache.h"
#include "Game/Rulesets/EngineProfileTable.h"
#include "Network/ModChannel.h"
#include "Network/ModPresence.h"
#include "Network/NetLink.h"
#include "Network/NetLog.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>

namespace {

constexpr uint16_t kHelloVersion = 1;
constexpr uint8_t kFlagAnswerMe = 1;

constexpr DWORD kHelloTtlMs = 20000;
constexpr DWORD kAnswerWaitMs = 30000;

constexpr int kVersionBytes = 16;
constexpr int kIdBytes = ModHandshake::kDataIdBytes;

constexpr int kNameBytes = 15;
constexpr const char* kPendingMark = "-?";

#pragma pack(push, 1)
struct Hello
{
	ModChannel::Header header;
	uint8_t flags;
	char modVersion[kVersionBytes];
	char wanted[kIdBytes];
	char loaded[kIdBytes];
};
#pragma pack(pop)

uint64_t g_peer = 0;
volatile LONG64 g_heardFrom = 0;
DWORD g_trackedAt = 0;
bool g_asked = false;
bool g_sent = false;
char g_sentWanted[kIdBytes] = "";
char g_sentLoaded[kIdBytes] = "";

ModHandshake::PeerState g_state = ModHandshake::Peer_None;
char g_peerVersion[kVersionBytes] = "";
char g_peerWanted[kIdBytes] = "";
char g_peerLoaded[kIdBytes] = "";

char g_status[192] = "no session";

void UpdateStatus()
{
	switch (g_state)
	{
	case ModHandshake::Peer_Waiting:
		strncpy_s(g_status, "connected, waiting for the other side's hello", _TRUNCATE);
		return;
	case ModHandshake::Peer_Modded:
		sprintf_s(g_status, "the other side runs %s, picked %s, has %s loaded", g_peerVersion, g_peerWanted,
			g_peerLoaded);
		return;
	case ModHandshake::Peer_Unmodded:
		strncpy_s(g_status, "the other side shows no sign of the mod, so nothing is sent to it", _TRUNCATE);
		return;
	default:
		strncpy_s(g_status, "no session", _TRUNCATE);
		return;
	}
}

bool LocalChanged()
{
	char wanted[kIdBytes] = {};
	char loaded[kIdBytes] = {};
	ModHandshake::DescribeData(GamePatches::ChosenIndex(), wanted, sizeof(wanted));
	ModHandshake::DescribeData(GamePatches::BootIndex(), loaded, sizeof(loaded));

	return strcmp(wanted, g_sentWanted) != 0 || strcmp(loaded, g_sentLoaded) != 0;
}

void QueueHello(uint8_t flags)
{
	Hello hello = {};
	hello.header.magic = ModChannel::kMagic;
	hello.header.version = kHelloVersion;
	hello.header.kind = ModChannel::kKindHello;
	hello.flags = flags;
	strncpy_s(hello.modVersion, UNI2_IM_VERSION, _TRUNCATE);

	ModHandshake::DescribeData(GamePatches::ChosenIndex(), hello.wanted, sizeof(hello.wanted));
	ModHandshake::DescribeData(GamePatches::BootIndex(), hello.loaded, sizeof(hello.loaded));

	if (!ModChannel::SendToPeer(&hello, sizeof(hello), kHelloTtlMs, (flags & kFlagAnswerMe) != 0 ? "hello" : "hello answer"))
		return;

	g_sent = true;
	strncpy_s(g_sentWanted, hello.wanted, _TRUNCATE);
	strncpy_s(g_sentLoaded, hello.loaded, _TRUNCATE);
}

void Track(uint64_t peer)
{
	if (peer == g_peer)
		return;

	g_peer = peer;
	g_trackedAt = GetTickCount();
	g_asked = false;
	g_sent = false;
	g_peerVersion[0] = 0;
	g_peerWanted[0] = 0;
	g_peerLoaded[0] = 0;
	g_state = peer != 0 ? ModHandshake::Peer_Waiting : ModHandshake::Peer_None;

	UpdateStatus();
}

void Wait()
{
	const bool listed = ModPresence::HasMember(g_peer);

	if (listed && !ModPresence::PeerHasMod(g_peer))
	{
		g_state = ModHandshake::Peer_Unmodded;
		UpdateStatus();
		NetLog::Write("handshake: %llu has no mod marker in the room, the mod stays silent towards it",
			static_cast<unsigned long long>(g_peer));
		return;
	}

	if (listed && !g_asked)
	{
		g_asked = true;
		QueueHello(kFlagAnswerMe);
		NetLog::Write("handshake: %llu carries the mod marker, hello queued", static_cast<unsigned long long>(g_peer));
	}

	if (GetTickCount() - g_trackedAt < kAnswerWaitMs)
		return;

	g_state = ModHandshake::Peer_Unmodded;
	UpdateStatus();
	NetLog::Write("handshake: no hello back from %llu", static_cast<unsigned long long>(g_peer));
}

size_t NameLength(const char* id)
{
	const char* const mark = strrchr(id, '-');

	return mark != nullptr ? static_cast<size_t>(mark - id) : strlen(id);
}

void NamePatch(const GamePatches::Patch& patch, char* out, int size)
{
	if (patch.ruleset != Ruleset::Uni2)
	{
		strncpy_s(out, size, Rulesets::Name(patch.ruleset), _TRUNCATE);
		return;
	}

	if (patch.version > 0)
	{
		sprintf_s(out, size, "v%d", patch.version);
		return;
	}

	strncpy_s(out, size, patch.id.c_str(), _TRUNCATE);
}

void SanitiseField(char* text, size_t size)
{
	text[size - 1] = 0;

	for (size_t i = 0; i < size && text[i] != 0; ++i)
	{
		const unsigned char c = static_cast<unsigned char>(text[i]);

		if (c < 0x20 || c == 0x7f)
			text[i] = ' ';
	}
}

void HandleHello(const uint8_t* data, int size, uint64_t from)
{
	if (size < static_cast<int>(sizeof(Hello)) || from == 0 || from != NetLink::Peer())
		return;

	Hello hello = {};
	memcpy(&hello, data, sizeof(hello));

	if (hello.header.version != kHelloVersion)
		return;

	Track(from);

	SanitiseField(hello.modVersion, sizeof(hello.modVersion));
	SanitiseField(hello.wanted, sizeof(hello.wanted));
	SanitiseField(hello.loaded, sizeof(hello.loaded));

	InterlockedExchange64(&g_heardFrom, static_cast<LONG64>(from));
	g_state = ModHandshake::Peer_Modded;
	strncpy_s(g_peerVersion, hello.modVersion, _TRUNCATE);
	strncpy_s(g_peerWanted, hello.wanted, _TRUNCATE);
	strncpy_s(g_peerLoaded, hello.loaded, _TRUNCATE);
	UpdateStatus();

	NetLog::Write("handshake: %llu runs %s, picked %s, %s loaded", static_cast<unsigned long long>(from), g_peerVersion,
		g_peerWanted, g_peerLoaded);

	if ((hello.flags & kFlagAnswerMe) == 0 || g_sent)
		return;

	QueueHello(0);
}

}

void ModHandshake::Initialize()
{
	ModChannel::Register(ModChannel::kKindHello, &HandleHello);
}

void ModHandshake::Update()
{
	Track(NetLink::HasPeer() ? NetLink::Peer() : 0);

	if (g_state == Peer_Unmodded && !g_asked && ModPresence::PeerHasMod(g_peer))
		g_state = Peer_Waiting;

	if (g_state == Peer_Waiting)
	{
		Wait();
		return;
	}

	if (g_state == Peer_Modded && g_sent && LocalChanged())
		QueueHello(0);
}

ModHandshake::PeerState ModHandshake::GetPeerState()
{
	return g_state;
}

bool ModHandshake::PeerHasMod()
{
	return g_state == Peer_Modded;
}

bool ModHandshake::HeardFrom(uint64_t id)
{
	return id != 0 && static_cast<uint64_t>(InterlockedCompareExchange64(&g_heardFrom, 0, 0)) == id;
}

const char* ModHandshake::PeerVersion()
{
	return g_peerVersion;
}

const char* ModHandshake::PeerWanted()
{
	return g_peerWanted;
}

const char* ModHandshake::PeerLoaded()
{
	return g_peerLoaded;
}

void ModHandshake::DescribeData(int patchIndex, char* out, int size)
{
	const GamePatches::Patch* const patch = patchIndex >= 0 ? GamePatches::Get(patchIndex) : nullptr;

	if (patch == nullptr)
	{
		strncpy_s(out, size, kInstalled, _TRUNCATE);
		return;
	}

	char name[kNameBytes] = {};
	NamePatch(*patch, name, sizeof(name));

	uint32_t digest = 0;

	if (PatchDigestCache::Get(patchIndex, digest))
		sprintf_s(out, size, "%s-%08x", name, digest ^ EngineProfileTable::Fingerprint(patch->ruleset));
	else
		sprintf_s(out, size, "%s%s", name, kPendingMark);
}

int ModHandshake::IndexOfData(const char* id)
{
	if (id == nullptr || _stricmp(id, kInstalled) == 0)
		return -1;

	int missing = kNoData;

	for (int i = 0; i < GamePatches::Count(); ++i)
	{
		char name[kNameBytes] = {};
		NamePatch(*GamePatches::Get(i), name, sizeof(name));

		if (strlen(name) != NameLength(id) || _strnicmp(name, id, strlen(name)) != 0)
			continue;

		char described[kDataIdBytes] = {};
		DescribeData(i, described, sizeof(described));

		if (IsPending(described))
			missing = kDataPending;
		else if (_stricmp(described, id) == 0)
			return i;
	}

	return missing;
}

bool ModHandshake::IsPending(const char* id)
{
	const size_t length = strlen(id);
	const size_t mark = strlen(kPendingMark);

	return length > mark && strcmp(id + length - mark, kPendingMark) == 0;
}

bool ModHandshake::SamePatchName(const char* one, const char* other)
{
	const size_t length = NameLength(one);

	return length == NameLength(other) && _strnicmp(one, other, length) == 0;
}

const char* ModHandshake::GetStatusText()
{
	return g_status;
}
