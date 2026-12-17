#include "Network/RoomCharacters.h"

#include "Core/TextFile.h"
#include "Game/Characters/AddedCharacters.h"
#include "Game/Characters/GameRoster.h"
#include "Network/CharacterAnnouncement.h"
#include "Network/NetGate.h"
#include "Network/NetLog.h"
#include "Network/Steam/SteamInterfaces.h"

#include <Windows.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

using CharacterAnnouncement::Entry;

constexpr const char* kKey = "uni2im_chars";
constexpr DWORD kRetryMs = 5000;
constexpr DWORD kScanMs = 250;
constexpr long kNeverRead = -1;

SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<int> g_shared;

uint64_t g_lobby = 0;
uint64_t g_self = 0;
long g_ownRevision = kNeverRead;
std::vector<Entry> g_own;
std::string g_published;
DWORD g_lastAttempt = 0;
DWORD g_lastScan = 0;

void SetShared(std::vector<int> shared)
{
	AcquireSRWLockExclusive(&g_lock);
	const bool changed = shared != g_shared;
	g_shared.swap(shared);
	const size_t count = g_shared.size();
	ReleaseSRWLockExclusive(&g_lock);

	if (changed)
		NetLog::Write("room characters: %d of our %d added character(s) are on every side", static_cast<int>(count),
			static_cast<int>(g_own.size()));
}

void Forget(uint64_t lobby)
{
	g_lobby = lobby;
	g_published.clear();
	g_lastAttempt = 0;
	g_lastScan = 0;
	SetShared({});
}

Entry Describe(const AddedCharacters::Character& character)
{
	std::vector<CharacterAnnouncement::File> files;

	for (const AddedCharacters::File& file : character.files)
		files.push_back({ file.name, TextFile::ReadAll(file.path) });

	return { character.number, CharacterAnnouncement::Fingerprint(std::move(files)) };
}

void RefreshOwn()
{
	if (g_ownRevision == AddedCharacters::Revision())
		return;

	const std::vector<int> loaded = GameRoster::Numbers();

	if (loaded.empty())
		return;

	g_own.clear();

	for (const AddedCharacters::Character& character : AddedCharacters::List(g_ownRevision))
	{
		if (std::find(loaded.begin(), loaded.end(), character.number) != loaded.end())
			g_own.push_back(Describe(character));
	}
}

void Publish(DWORD now)
{
	const std::string text = CharacterAnnouncement::Encode(g_own);

	if (text == g_published || (g_lastAttempt != 0 && now - g_lastAttempt < kRetryMs))
		return;

	g_lastAttempt = now;

	if (!SteamInterfaces::SetLobbyMemberData(g_lobby, kKey, text.c_str()))
		return;

	g_published = text;
	NetLog::Write("room characters: told the room about %d added character(s)", static_cast<int>(g_own.size()));
}

void Scan(DWORD now)
{
	if (g_own.empty() || (g_lastScan != 0 && now - g_lastScan < kScanMs))
		return;

	g_lastScan = now;

	if (g_self == 0)
		g_self = SteamInterfaces::GetLocalSteamId();

	const int count = SteamInterfaces::GetNumLobbyMembers(g_lobby);

	if (g_self == 0 || count <= 0)
	{
		SetShared({});
		return;
	}

	std::vector<std::vector<Entry>> others;

	for (int i = 0; i < count; ++i)
	{
		const uint64_t id = SteamInterfaces::GetLobbyMemberByIndex(g_lobby, i);

		if (id != g_self)
			others.push_back(CharacterAnnouncement::Decode(SteamInterfaces::GetLobbyMemberData(g_lobby, id, kKey)));
	}

	SetShared(CharacterAnnouncement::Shared(g_own, others));
}

}

void RoomCharacters::Tick(const NetLink::Snapshot& snapshot)
{
	if (snapshot.lobby != g_lobby)
		Forget(snapshot.lobby);

	const bool idle = NetGate::MayTouchRoom(snapshot);

	if (idle)
		RefreshOwn();

	if (snapshot.lobby == 0)
		return;

	const DWORD now = GetTickCount();

	if (idle)
		Publish(now);

	Scan(now);
}

bool RoomCharacters::SharedByRoom(int character)
{
	AcquireSRWLockShared(&g_lock);
	const bool shared = std::find(g_shared.begin(), g_shared.end(), character) != g_shared.end();
	ReleaseSRWLockShared(&g_lock);
	return shared;
}
