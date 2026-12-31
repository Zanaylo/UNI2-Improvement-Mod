#include "Game/Patches/GamePatches.h"

#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/BattleDataReload.h"
#include "Game/Audio/BgmControl.h"
#include "Game/Files/DataSearchPath.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Menus/EnergyLabel.h"
#include "Game/Menus/OldBarPieces.h"
#include "Game/Patches/InstalledBuild.h"
#include "Game/Patches/PatchDigestCache.h"
#include "Game/Patches/PatchRoster.h"
#include "Game/Replays/ReplayState.h"
#include "Game/Battle/ScriptReload.h"
#include "Game/Rulesets/EngineProfile.h"

#include <cstdio>
#include <cstring>

namespace {

constexpr long kLoggedReads = 600;
constexpr long kLoggedMisses = 100;
constexpr const char* kBarArt = "grpdat\\cockpit\\gauge_00.dds";

SRWLOCK g_lock = SRWLOCK_INIT;
std::string g_prefix;
int g_active = -1;

int g_chosen = -1;
int g_replay = -1;
std::string g_bootId;
std::string g_homeId;
bool g_replayHeld = false;
bool g_sawPlayback = false;
bool g_loaded = false;
bool g_atNetworkMenu = false;
bool g_tablesOutdated = false;

const char* g_reason = "your pick";
std::string g_announcement;
volatile long g_read = 0;
volatile long g_missing = 0;
char g_status[256] = "not loaded";

FileIndex g_look;

const std::string* FindVisual(const GamePatches::Patch& patch, const std::string& key);

bool ShowsOldBars()
{
	if (EngineProfile::Active() == Ruleset::Uni2)
		return PatchLibrary::Visuals().uni1Hud && g_look.Find(kBarArt) != nullptr;

	const GamePatches::Patch* const active = PatchLibrary::Get(g_active);

	return active != nullptr && FindVisual(*active, kBarArt) != nullptr;
}

void PlaceBars()
{
	const bool oldFrame = ShowsOldBars();

	EnergyLabel::SetOldFrame(oldFrame);
	OldBarPieces::SetOldFrame(oldFrame);
}

void IndexLook()
{
	FileIndex look;
	const PatchVisuals::Choice& choice = PatchLibrary::Visuals();

	for (int i = 0; i < PatchLibrary::Count() && choice.DressesUni2(); ++i)
	{
		const GamePatches::Patch* const patch = PatchLibrary::Get(i);

		if (patch == nullptr || !patch->present || patch->ruleset != choice.uni1Source.version)
			continue;

		PatchLibrary::EnsureIndexed(i);

		for (const auto& entry : patch->files.Entries())
			look.Add(entry.first, entry.second);
	}

	AcquireSRWLockExclusive(&g_lock);
	g_look.Swap(look);
	ReleaseSRWLockExclusive(&g_lock);
	PlaceBars();
}

const std::string* FindVisual(const GamePatches::Patch& patch, const std::string& key)
{
	const PatchVisuals::Choice& choice = PatchLibrary::Visuals();
	const std::string replacement = PatchVisuals::Replacement(key, choice);

	if (!replacement.empty())
	{
		const std::string* const found = patch.files.Find(replacement);

		if (found != nullptr)
			return found;
	}

	return PatchVisuals::Keeps(key, choice) ? patch.files.Find(key) : nullptr;
}

void Take(int index, const std::string& prefix)
{
	AcquireSRWLockExclusive(&g_lock);
	g_active = index;
	g_prefix = prefix;
	ReleaseSRWLockExclusive(&g_lock);
}

bool ApplyPatch(int index)
{
	const GamePatches::Patch* const target = PatchLibrary::Get(index);

	if (target == nullptr)
		return false;

	if (target->isolated)
	{
		PatchLibrary::EnsureIndexed(index);
	}
	else
	{
		for (int i = 0; i <= index; ++i)
		{
			const GamePatches::Patch* const entry = PatchLibrary::Get(i);
			if (entry != nullptr && !entry->isolated)
				PatchLibrary::EnsureIndexed(i);
		}
	}

	const GamePatches::Patch* const patch = PatchLibrary::Get(index);

	if (patch == nullptr || !patch->present || patch->coverage.files == 0)
		return false;

	if (!EngineProfile::Apply(patch->ruleset, patch->version))
	{
		strncpy_s(g_status, "this game version does not accept the older engine rules", _TRUNCATE);
		LOG("GamePatches: %s", g_status);
		return false;
	}

	if (!DataSearchPath::Point(patch->prefix))
	{
		strncpy_s(g_status, "the game's data path could not be changed", _TRUNCATE);
		LOG("GamePatches: %s", g_status);
		return false;
	}

	std::string prefix = patch->prefix;

	if (!prefix.empty() && prefix.back() != '\\')
		prefix.push_back('\\');

	Take(index, prefix);
	PlaceBars();

	sprintf_s(g_status, "using %s: %d file(s), %d of %d characters", patch->name.c_str(),
		patch->coverage.files, patch->coverage.characters, patch->coverage.charactersWanted);

	LOG("GamePatches: %s", g_status);
	return true;
}

void ApplyInstalled()
{
	DataSearchPath::Release();
	EngineProfile::Release();
	Take(-1, std::string());
	PlaceBars();

	strncpy_s(g_status, "using the installed game", _TRUNCATE);
	LOG("GamePatches: %s", g_status);
}

bool Drifted(int index)
{
	const GamePatches::Patch* const patch = PatchLibrary::Get(index);

	if (patch == nullptr)
		return false;

	return !DataSearchPath::PointsAt(patch->prefix);
}

void Say(const std::string& text)
{
	AcquireSRWLockExclusive(&g_lock);
	g_announcement = text;
	ReleaseSRWLockExclusive(&g_lock);
}

void Announce()
{
	if (!g_replayHeld)
		return;

	const GamePatches::Patch* const patch = PatchLibrary::Get(g_active);

	Say(patch != nullptr
		? "Replay recorded on " + patch->name
		: std::string("Replay on the installed game"));
}

void GuardOnline()
{
	const bool here = BgmControl::GetLastRequested() == GameOffsets::kBgmNetworkMenu ||
		OnlineState::IsOnline() || OnlineState::HasSession();

	if (here == g_atNetworkMenu)
		return;

	g_atNetworkMenu = here;

	if (!here)
		return;

	const int wanted = g_chosen >= 0 ? g_chosen : PatchLibrary::IndexOfId(g_homeId.c_str());
	const GamePatches::Patch* const patch = PatchLibrary::Get(wanted);

	if (patch == nullptr)
		return;

	Say(patch->name + " is used online in player matches when both players picked it. "
		"Any other match uses the installed game.");

	LOG("GamePatches: the network menu opened while %s is loaded", patch->name.c_str());
}

void RebuildTables()
{
	if (!PatchLibrary::ReloadsTables() || !ScriptReload::Run())
		return;

	const GamePatches::Patch* const patch = PatchLibrary::Get(g_active);

	g_bootId = patch != nullptr ? patch->id : std::string();
}

void PointAt(int index)
{
	if (index < 0 || !ApplyPatch(index))
		ApplyInstalled();
}

const char* NameOf(int index)
{
	const GamePatches::Patch* const patch = PatchLibrary::Get(index);

	return patch != nullptr ? patch->name.c_str() : "the installed game";
}

void ApplyIndex(int index)
{
	if (index == g_active && !Drifted(index))
		return;

	const bool changed = index != g_active;

	if (changed)
	{
		InterlockedExchange(&g_read, 0);
		InterlockedExchange(&g_missing, 0);
	}

	PointAt(index);

	if (!changed)
	{
		LOG("GamePatches: the game had dropped %s, so its battle data is read again", NameOf(index));
		g_tablesOutdated = true;
		return;
	}

	RebuildTables();
	Announce();
}

void RefreshOutdatedTables()
{
	if (!g_tablesOutdated || !BattleDataReload::CanRunNow())
		return;

	g_tablesOutdated = false;
	BattleDataReload::Run();
	LOG("GamePatches: the files of %s were updated, so its battle data was loaded again", NameOf(g_active));
}

int Desired()
{
	g_reason = "picked at startup";
	return PatchLibrary::IndexOfId(g_bootId.c_str());
}

void HoldForReplay(int wanted)
{
	g_replay = wanted;
	g_replayHeld = true;
	g_sawPlayback = false;

	if (GamePatches::TablesAgreeWith(wanted))
		return;

	const GamePatches::Patch* const patch = PatchLibrary::Get(wanted);

	LOG("GamePatches: this replay was recorded on %s, and the game started on something else",
		patch != nullptr ? patch->name.c_str() : "another build");
}

void ReleaseReplayHold()
{
	if (!g_replayHeld)
		return;

	if (ReplayState::IsPlaying())
	{
		g_sawPlayback = true;
		return;
	}

	if (g_sawPlayback)
		g_replayHeld = false;
}

void Remember()
{
	const GamePatches::Patch* const chosen = PatchLibrary::Get(g_chosen);

	PatchLibrary::RememberActive(chosen != nullptr ? chosen->id.c_str() : "");
}

}

void GamePatches::Load()
{
	PatchLibrary::Load();
	g_loaded = true;
}

int GamePatches::Count()
{
	if (!g_loaded)
		Load();

	return PatchLibrary::Count();
}

const GamePatches::Patch* GamePatches::Get(int index)
{
	if (!g_loaded)
		Load();

	return PatchLibrary::Get(index);
}

int GamePatches::ActiveIndex()
{
	return g_active;
}

int GamePatches::ChosenIndex()
{
	return g_chosen;
}

int GamePatches::BootIndex()
{
	return PatchLibrary::IndexOfId(g_bootId.c_str());
}

int GamePatches::HomeIndex()
{
	return PatchLibrary::IndexOfId(g_homeId.c_str());
}

bool GamePatches::HasCharacter(int character)
{
	const Patch* const patch = PatchLibrary::Get(BootIndex());

	return patch == nullptr || PatchRoster::Has(patch->ruleset, patch->version, character);
}

bool GamePatches::SwitchTables(int index, const char* why)
{
	const Patch* const patch = PatchLibrary::Get(index);
	const int target = patch != nullptr ? index : -1;

	if (target == BootIndex())
		return true;

	if (!BattleDataReload::CanRunNow())
		return false;

	const int from = BootIndex();

	g_bootId = patch != nullptr ? patch->id : std::string();
	PointAt(target);

	if (g_active == target && BattleDataReload::Run())
	{
		LOG("GamePatches: %s - battle data %s -> %s", why, NameOf(from), NameOf(target));
		Say(std::string("Battle data is now ") + NameOf(target) + " (" + why + ").");
		return true;
	}

	LOG("GamePatches: %s - %s could not be rebuilt (%s), going back to the installed game", why,
		NameOf(target), BattleDataReload::StatusText());

	g_bootId.clear();
	PointAt(-1);
	BattleDataReload::Run();

	Say(std::string("Could not switch battle data to ") + NameOf(target) +
		", the installed game is loaded instead.");
	return false;
}

int GamePatches::ReplayWanted()
{
	return g_replayHeld ? g_replay : -1;
}

bool GamePatches::TablesAgreeWith(int index)
{
	if (index == BootIndex())
		return true;

	const Patch* const patch = PatchLibrary::Get(index);

	return BootIndex() < 0 && patch != nullptr && InstalledBuild::Is(patch->released, GetGameBuildStamp());
}

void GamePatches::ApplyForReset(int index)
{
	const Patch* const patch = PatchLibrary::Get(index);

	g_chosen = patch != nullptr ? index : -1;
	g_bootId = patch != nullptr ? patch->id : std::string();
	g_homeId = g_bootId;
	g_replayHeld = false;
	g_sawPlayback = false;

	PatchLibrary::RememberActive(patch != nullptr ? patch->id.c_str() : "");

	ApplyIndex(g_chosen);

	LOG("GamePatches: %s is in place, the game is about to read it from the start",
		patch != nullptr ? patch->name.c_str() : "the installed game");
}

bool GamePatches::Find(const std::string& name, std::string& out)
{
	return Resolve((g_prefix + name).c_str(), out) == Answer_Found;
}

void GamePatches::SetVisuals(const PatchVisuals::Choice& choice)
{
	PatchLibrary::SetVisuals(choice);
	IndexLook();
}

bool GamePatches::FindUni1Look(const char* path, std::string& out)
{
	if (path == nullptr || !g_loaded || !PatchLibrary::Visuals().DressesUni2() ||
		EngineProfile::Active() != Ruleset::Uni2)
	{
		return false;
	}

	const std::string key = PatchVisuals::GameKey(FileIndex::Key(path, strlen(path)));
	const std::string wanted = PatchVisuals::Uni1Look(key, PatchLibrary::Visuals());
	const std::string unfixed = PatchVisuals::UnfixedUni1Look(key, PatchLibrary::Visuals());

	if (wanted.empty())
		return false;

	AcquireSRWLockShared(&g_lock);
	const std::string* found = unfixed.empty() ? nullptr : g_look.Find(unfixed);

	if (found == nullptr)
		found = g_look.Find(wanted);

	if (found != nullptr)
		out = *found;

	ReleaseSRWLockShared(&g_lock);
	return found != nullptr;
}

GamePatches::Answer GamePatches::Resolve(const char* path, std::string& out)
{
	if (path == nullptr || path[0] == 0 || g_active < 0)
		return Answer_NotOurs;

	AcquireSRWLockShared(&g_lock);

	const size_t prefix = g_prefix.size();
	const bool ours = prefix != 0 && _strnicmp(path, g_prefix.c_str(), prefix) == 0;
	const std::string* found = nullptr;
	std::string olderName;

	if (ours)
	{
		const std::string key = FileIndex::Key(path + prefix, strlen(path + prefix));
		const Patch* const active = PatchLibrary::Get(g_active);

		if (active != nullptr && active->isolated)
		{
			found = FindVisual(*active, key);
		}
		else
		{
			for (int i = g_active; i >= 0 && found == nullptr; --i)
			{
				const Patch* const patch = PatchLibrary::Get(i);

				if (patch == nullptr || patch->isolated)
					continue;

				found = patch->files.Find(key);

				if (found != nullptr && i != g_active)
					olderName = patch->name;
			}
		}
	}

	if (found != nullptr)
		out = *found;

	ReleaseSRWLockShared(&g_lock);

	if (!ours)
		return Answer_NotOurs;

	if (found == nullptr)
	{
		if (InterlockedIncrement(&g_missing) <= kLoggedMisses)
			LOG("GamePatches: %s is in no patch, the installed game answers it", path + prefix);

		return Answer_Missing;
	}

	if (InterlockedIncrement(&g_read) <= kLoggedReads)
	{
		if (olderName.empty())
			LOG("GamePatches: %s -> %s", path + prefix, out.c_str());
		else
			LOG("GamePatches: %s -> %s, carried back from %s", path + prefix, out.c_str(),
				olderName.c_str());
	}

	return Answer_Found;
}

int GamePatches::FilesRead()
{
	return static_cast<int>(g_read);
}

int GamePatches::FilesMissing()
{
	return static_cast<int>(g_missing);
}

const char* GamePatches::WhyActive()
{
	return g_reason;
}

bool GamePatches::TakeAnnouncement(std::string& out)
{
	AcquireSRWLockExclusive(&g_lock);

	const bool pending = !g_announcement.empty();

	if (pending)
	{
		out = g_announcement;
		g_announcement.clear();
	}

	ReleaseSRWLockExclusive(&g_lock);
	return pending;
}

bool GamePatches::IsAuto()
{
	return PatchLibrary::Automatic();
}

void GamePatches::SetAuto(bool enabled)
{
	PatchLibrary::SetAutomatic(enabled);
}

bool GamePatches::IsSupported()
{
	return DataSearchPath::IsSupported();
}

bool GamePatches::RebuildsTables()
{
	return PatchLibrary::ReloadsTables();
}

void GamePatches::SetRebuildsTables(bool enabled)
{
	PatchLibrary::SetReloadsTables(enabled);
}

bool GamePatches::CanRebuildTables()
{
	return ScriptReload::IsSupported();
}

const char* GamePatches::RebuildStatus()
{
	return ScriptReload::StatusText();
}

void GamePatches::Update()
{
	if (!g_loaded)
		return;

	ReleaseReplayHold();
	GuardOnline();
	ApplyIndex(Desired());
	RefreshOutdatedTables();
}

void GamePatches::Choose(int index)
{
	g_chosen = index >= 0 && index < Count() ? index : -1;
	g_replayHeld = false;
	g_sawPlayback = false;

	PatchDigestCache::Forget();
	Remember();
	Announce();
}

void GamePatches::OnReplayStarting(const SYSTEMTIME& when)
{
	if (!IsAuto())
		return;

	const int wanted = ForDate(when);

	if (wanted < 0)
	{
		LOG("GamePatches: no patch covers a replay from %04d-%02d-%02d",
			when.wYear, when.wMonth, when.wDay);
		return;
	}

	HoldForReplay(wanted);
}

bool GamePatches::OnReplayStarting(const std::string& patchId)
{
	if (!IsAuto())
		return true;

	if (!g_loaded)
		Load();

	const int wanted = PatchLibrary::IndexOfId(patchId.c_str());
	const Patch* const patch = PatchLibrary::Get(wanted);

	if (patch == nullptr || !patch->present)
		return false;

	HoldForReplay(wanted);
	return true;
}

void GamePatches::ApplyRemembered()
{
	Load();
	IndexLook();

	const std::string remembered = PatchLibrary::RememberedActive();

	g_chosen = PatchLibrary::IndexOfId(remembered.c_str());
	g_bootId = g_chosen >= 0 ? remembered : std::string();
	g_homeId = g_bootId;

	if (!remembered.empty() && g_chosen < 0)
		LOG("GamePatches: the remembered patch '%s' is not on the list any more", remembered.c_str());

	if (!remembered.empty())
	{
		PatchLibrary::RememberActive("");
		LOG("GamePatches: the pick is used up - the next plain launch is the installed game");
	}

	ApplyIndex(g_chosen);
}

int GamePatches::ForDate(const SYSTEMTIME& when)
{
	if (!g_loaded)
		Load();

	return PatchLibrary::Newest(when);
}

bool GamePatches::Import(const std::string& folder, const std::string& name, char* status,
	int statusSize)
{
	if (!g_loaded)
		Load();

	const Patch* const previouslyChosen = PatchLibrary::Get(g_chosen);
	const std::string chosenId = previouslyChosen != nullptr ? previouslyChosen->id : std::string();

	if (!PatchLibrary::Add(folder, name, status, statusSize))
		return false;

	PatchDigestCache::Forget();

	g_chosen = chosenId.empty()
		? PatchLibrary::IndexOfId(PatchLibrary::RememberedActive().c_str())
		: PatchLibrary::IndexOfId(chosenId.c_str());
	ApplyIndex(Desired());
	return true;
}

bool GamePatches::AdoptImport(std::unique_ptr<PatchLibrary::Patch> patch,
	const std::string& note, const SYSTEMTIME& released, char* status, int statusSize,
	Ruleset ruleset, bool isolated)
{
	if (!g_loaded)
		Load();

	const std::string id = patch != nullptr ? patch->id : std::string();

	AcquireSRWLockExclusive(&g_lock);
	const bool added = PatchLibrary::Adopt(std::move(patch), note, released, status, statusSize, ruleset, isolated);
	ReleaseSRWLockExclusive(&g_lock);

	g_tablesOutdated |= !added && !id.empty() && _stricmp(id.c_str(), g_bootId.c_str()) == 0;
	return added;
}

void GamePatches::FinishImport()
{
	const Patch* const previouslyChosen = PatchLibrary::Get(g_chosen);
	const std::string chosenId = previouslyChosen != nullptr ? previouslyChosen->id : std::string();

	PatchLibrary::Save();
	IndexLook();
	PatchDigestCache::Forget();

	g_chosen = chosenId.empty()
		? PatchLibrary::IndexOfId(PatchLibrary::RememberedActive().c_str())
		: PatchLibrary::IndexOfId(chosenId.c_str());
	ApplyIndex(Desired());
}

void GamePatches::SetDate(int index, const SYSTEMTIME& released)
{
	const Patch* const chosen = PatchLibrary::Get(g_chosen);
	const std::string id = chosen != nullptr ? chosen->id : std::string();

	PatchLibrary::SetDate(index, released);
	PatchDigestCache::Forget();

	g_chosen = PatchLibrary::IndexOfId(id.c_str());
	ApplyIndex(Desired());
}

void GamePatches::Describe(int index, const std::string& note, const SYSTEMTIME& released)
{
	const Patch* const chosen = PatchLibrary::Get(g_chosen);
	const std::string id = chosen != nullptr ? chosen->id : std::string();

	PatchLibrary::Describe(index, note, released);
	PatchDigestCache::Forget();

	g_chosen = PatchLibrary::IndexOfId(id.c_str());
	ApplyIndex(Desired());
}

bool GamePatches::Forget(int index)
{
	ApplyInstalled();

	const Patch* const chosen = PatchLibrary::Get(g_chosen);
	const std::string id = index == g_chosen || chosen == nullptr ? std::string() : chosen->id;

	if (!PatchLibrary::Remove(index))
		return false;

	PatchDigestCache::Forget();

	g_chosen = PatchLibrary::IndexOfId(id.c_str());
	g_replayHeld = false;

	Remember();
	ApplyIndex(Desired());
	return true;
}

std::string GamePatches::Root()
{
	return PatchLibrary::Root();
}

const char* GamePatches::StatusText()
{
	return g_status;
}
