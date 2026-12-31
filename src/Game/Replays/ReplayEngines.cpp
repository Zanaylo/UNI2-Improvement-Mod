#include "Game/Replays/ReplayEngines.h"

#include "Core/FileSystem.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameState.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Replays/ReplayState.h"
#include "Game/Replays/ReplayTime.h"
#include "Game/Rulesets/EngineProfileTable.h"

namespace {

std::vector<ReplayEngineTag::Entry> g_history;
bool g_loaded = false;

std::string HistoryPath()
{
	return GetModRootPath("ReplayEngines.txt");
}

std::vector<ReplayEngineTag::Entry>& History()
{
	if (g_loaded)
		return g_history;

	g_loaded = true;

	std::vector<uint8_t> bytes;

	if (ReadWholeFile(HistoryPath(), bytes))
		g_history = ReplayEngineTag::Parse(std::string(bytes.begin(), bytes.end()));

	return g_history;
}

void Save()
{
	const std::string text = ReplayEngineTag::Format(g_history);

	if (!WriteWholeFile(HistoryPath(), std::vector<uint8_t>(text.begin(), text.end())))
		LOG("replay engines: %s could not be written", HistoryPath().c_str());
}

ReplayEngineTag::Tag Current()
{
	const int active = GamePatches::ActiveIndex();
	const GamePatches::Patch* const patch = GamePatches::Get(active);

	if (patch == nullptr)
		return {};

	return { patch->id, ReplayEngines::EngineOf(active) };
}

}

uint32_t ReplayEngines::EngineOf(int patchIndex)
{
	const GamePatches::Patch* const patch = GamePatches::Get(patchIndex);
	return patch != nullptr ? EngineProfileTable::Fingerprint(patch->ruleset) : 0;
}

void ReplayEngines::Observe()
{
	if (!GameState::IsInMatch() || ReplayState::IsPlaying())
		return;

	SYSTEMTIME now = {};
	GetLocalTime(&now);

	if (ReplayEngineTag::Note(History(), ReplayTime::Key(now), Current()))
		Save();
}

ReplayEngineTag::Tag ReplayEngines::At(const SYSTEMTIME& saved)
{
	return ReplayEngineTag::At(History(), ReplayTime::Key(saved));
}
