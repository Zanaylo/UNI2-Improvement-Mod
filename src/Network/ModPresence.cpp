#include "Network/ModPresence.h"

#include "Core/info.h"
#include "Network/NetGate.h"
#include "Network/NetLog.h"
#include "Network/Steam/SteamInterfaces.h"

#include <Windows.h>

#include <atomic>
#include <cstring>

namespace {

constexpr const char* kMemberKey = "uni2im";
constexpr const char* kPickKey = "uni2im_pick";
constexpr const char* kGekkoKey = "uni2_gekkonet";
constexpr const char* kRematchKey = "uni2im_rematch";
constexpr const char* kRematchReloads = "2";
constexpr const char* kChoosingKey = "uni2im_choosing";
constexpr const char* kChoosing = "1";
constexpr DWORD kRetryMs = 5000;
constexpr DWORD kScanMs = 1000;

SRWLOCK g_lock = SRWLOCK_INIT;
ModPresence::Member g_members[ModPresence::kMaxMembers] = {};
ModPresence::Member g_scan[ModPresence::kMaxMembers] = {};
int g_roomSize = 0;
int g_modCount = 0;
int g_gekkoCount = 0;
uint64_t g_lobby = 0;
uint64_t g_self = 0;

char g_pick[ModHandshake::kDataIdBytes] = "";
char g_publishedPick[ModHandshake::kDataIdBytes] = "";
char g_attemptedPick[ModHandshake::kDataIdBytes] = "";
bool g_published = false;
std::atomic<bool> g_reloadsRematch{ false };
DWORD g_lastAttempt = 0;
DWORD g_lastScan = 0;

uint64_t CurrentLobby()
{
	AcquireSRWLockShared(&g_lock);
	const uint64_t lobby = g_lobby;
	ReleaseSRWLockShared(&g_lock);
	return lobby;
}

void Forget(uint64_t lobby)
{
	AcquireSRWLockExclusive(&g_lock);
	g_lobby = lobby;
	g_roomSize = 0;
	g_modCount = 0;
	g_gekkoCount = 0;
	ReleaseSRWLockExclusive(&g_lock);

	g_published = false;
	g_publishedPick[0] = 0;
	g_attemptedPick[0] = 0;
	g_lastAttempt = 0;
	g_lastScan = 0;
}

void Publish(uint64_t lobby, DWORD now)
{
	char pick[ModHandshake::kDataIdBytes] = {};

	AcquireSRWLockShared(&g_lock);
	strncpy_s(pick, g_pick, _TRUNCATE);
	ReleaseSRWLockShared(&g_lock);

	if (g_published && strcmp(pick, g_publishedPick) == 0)
		return;

	if (g_lastAttempt != 0 && strcmp(pick, g_attemptedPick) == 0 && now - g_lastAttempt < kRetryMs)
		return;

	g_lastAttempt = now;
	strncpy_s(g_attemptedPick, pick, _TRUNCATE);

	if (!SteamInterfaces::SetLobbyMemberData(lobby, kMemberKey, UNI2_IM_VERSION) ||
		!SteamInterfaces::SetLobbyMemberData(lobby, kPickKey, pick) ||
		(g_reloadsRematch && !SteamInterfaces::SetLobbyMemberData(lobby, kRematchKey, kRematchReloads)))
	{
		return;
	}

	g_published = true;
	strncpy_s(g_publishedPick, pick, _TRUNCATE);
	NetLog::Write("presence: marked this player as modded in lobby %llu, pick %s", static_cast<unsigned long long>(lobby),
		pick);
}

void Scan(uint64_t lobby, DWORD now)
{
	if (g_lastScan != 0 && now - g_lastScan < kScanMs)
		return;

	g_lastScan = now;

	if (g_self == 0)
	{
		const uint64_t self = SteamInterfaces::GetLocalSteamId();
		AcquireSRWLockExclusive(&g_lock);
		g_self = self;
		ReleaseSRWLockExclusive(&g_lock);
	}

	const int count = SteamInterfaces::GetNumLobbyMembers(lobby);
	const int size = count < ModPresence::kMaxMembers ? count : ModPresence::kMaxMembers;
	int modded = 0;
	int gekko = 0;

	for (int i = 0; i < size; ++i)
	{
		ModPresence::Member& member = g_scan[i];
		member = {};
		member.id = SteamInterfaces::GetLobbyMemberByIndex(lobby, i);

		if (member.id == 0)
			continue;

		const char* const gekkoVal = SteamInterfaces::GetLobbyMemberData(lobby, member.id, kGekkoKey);
		if (gekkoVal[0] == '1' && gekkoVal[1] == '\0')
		{
			member.hasGekko = true;
			++gekko;
		}

		const char* const version = SteamInterfaces::GetLobbyMemberData(lobby, member.id, kMemberKey);

		if (version[0] == 0)
			continue;

		strncpy_s(member.version, version, _TRUNCATE);
		strncpy_s(member.pick, SteamInterfaces::GetLobbyMemberData(lobby, member.id, kPickKey), _TRUNCATE);
		member.reloadsRematch =
			strcmp(SteamInterfaces::GetLobbyMemberData(lobby, member.id, kRematchKey), kRematchReloads) == 0;
		member.hasMod = true;
		++modded;
	}

	bool picksChanged = size != g_roomSize;

	AcquireSRWLockExclusive(&g_lock);
	for (int i = 0; i < size && !picksChanged; ++i)
	{
		if (g_members[i].id != g_scan[i].id || g_members[i].hasMod != g_scan[i].hasMod ||
			strcmp(g_members[i].pick, g_scan[i].pick) != 0)
		{
			picksChanged = true;
		}
	}

	const bool changed = modded != g_modCount || gekko != g_gekkoCount || size != g_roomSize;
	memcpy(g_members, g_scan, sizeof(g_members));
	g_roomSize = size;
	g_modCount = modded;
	g_gekkoCount = gekko;
	ReleaseSRWLockExclusive(&g_lock);

	if (changed)
		NetLog::Write("presence: %d of %d in lobby %llu run the mod (%d with GekkoNet)", modded, size,
			static_cast<unsigned long long>(lobby), gekko);

	if (picksChanged && modded > 0)
	{
		for (int i = 0; i < size; ++i)
		{
			if (!g_scan[i].hasMod)
				continue;

			NetLog::Write("presence: member %llu pick '%s'",
				static_cast<unsigned long long>(g_scan[i].id),
				g_scan[i].pick[0] != '\0' ? g_scan[i].pick : "(none)");
		}
	}
}

}

void ModPresence::SetPick(const char* pick)
{
	AcquireSRWLockExclusive(&g_lock);
	strncpy_s(g_pick, pick != nullptr ? pick : "", _TRUNCATE);
	ReleaseSRWLockExclusive(&g_lock);
}

void ModPresence::AnnounceRematchReload()
{
	g_reloadsRematch = true;
}

bool ModPresence::AnnounceChoosing(bool choosing)
{
	return SteamInterfaces::SetLobbyMemberData(CurrentLobby(), kChoosingKey, choosing ? kChoosing : "");
}

bool ModPresence::IsChoosing(uint64_t id)
{
	const uint64_t lobby = CurrentLobby();

	return lobby != 0 && id != 0 &&
		strcmp(SteamInterfaces::GetLobbyMemberData(lobby, id, kChoosingKey), kChoosing) == 0;
}

void ModPresence::Tick(const NetLink::Snapshot& snapshot)
{
	if (snapshot.lobby != g_lobby)
		Forget(snapshot.lobby);

	if (snapshot.lobby == 0)
		return;

	const DWORD now = GetTickCount();

	if (NetGate::MayTouchRoom(snapshot))
		Publish(snapshot.lobby, now);

	// Keep scanning the local Steam lobby member cache even while a match is running
	// so late-joining room members are discovered by RoomWatchHost (Join in Progress).
	Scan(snapshot.lobby, now);
}

bool ModPresence::InRoom()
{
	AcquireSRWLockShared(&g_lock);
	const bool inRoom = g_lobby != 0;
	ReleaseSRWLockShared(&g_lock);
	return inRoom;
}

int ModPresence::RoomSize()
{
	AcquireSRWLockShared(&g_lock);
	const int size = g_roomSize;
	ReleaseSRWLockShared(&g_lock);
	return size;
}

int ModPresence::ModCount()
{
	AcquireSRWLockShared(&g_lock);
	const int count = g_modCount;
	ReleaseSRWLockShared(&g_lock);
	return count;
}

int ModPresence::GekkoCount()
{
	AcquireSRWLockShared(&g_lock);
	const int count = g_gekkoCount;
	ReleaseSRWLockShared(&g_lock);
	return count;
}

bool ModPresence::MemberAt(int index, Member& out)
{
	AcquireSRWLockShared(&g_lock);

	const bool valid = index >= 0 && index < g_roomSize;

	if (valid)
		out = g_members[index];

	ReleaseSRWLockShared(&g_lock);
	return valid;
}

bool ModPresence::HasMember(uint64_t id)
{
	if (id == 0)
		return false;

	bool found = false;

	AcquireSRWLockShared(&g_lock);

	for (int i = 0; i < g_roomSize; ++i)
	{
		if (g_members[i].id == id)
		{
			found = true;
			break;
		}
	}

	ReleaseSRWLockShared(&g_lock);
	return found;
}

bool ModPresence::PeerHasMod(uint64_t id)
{
	if (id == 0)
		return false;

	bool hasMod = false;

	AcquireSRWLockShared(&g_lock);

	for (int i = 0; i < g_roomSize; ++i)
	{
		if (g_members[i].id == id)
			hasMod = g_members[i].hasMod;
	}

	ReleaseSRWLockShared(&g_lock);
	return hasMod;
}

bool ModPresence::PeerHasGekko(uint64_t id)
{
	if (id == 0)
		return false;

	bool hasGekko = false;

	AcquireSRWLockShared(&g_lock);

	for (int i = 0; i < g_roomSize; ++i)
	{
		if (g_members[i].id == id)
			hasGekko = g_members[i].hasGekko;
	}

	ReleaseSRWLockShared(&g_lock);
	return hasGekko;
}

bool ModPresence::FindMember(uint64_t id, Member& out)
{
	if (id == 0)
		return false;

	bool found = false;

	AcquireSRWLockShared(&g_lock);

	for (int i = 0; i < g_roomSize && !found; ++i)
	{
		found = g_members[i].id == id;

		if (found)
			out = g_members[i];
	}

	ReleaseSRWLockShared(&g_lock);
	return found;
}

bool ModPresence::ReloadsRematch(uint64_t id)
{
	Member member = {};

	return FindMember(id, member) && member.reloadsRematch;
}

bool ModPresence::IsSelf(uint64_t id)
{
	AcquireSRWLockShared(&g_lock);
	const bool self = id != 0 && id == g_self;
	ReleaseSRWLockShared(&g_lock);
	return self;
}
