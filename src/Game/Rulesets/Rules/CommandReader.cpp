#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/CommandReaderRule.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Hooks/GameHook.h"

#include <algorithm>

namespace {

struct Options
{
	int flags;
	int mirrored;
	int first;
	int lastDelay;
	int longDelay;
};

struct Position
{
	const void* ring;
	int index;
};

typedef int(__fastcall* MatchCommandFn)(void* slot, void* unused, const void* command, const Position* position,
	const Options* options);

constexpr int kLastDelay = 2;

GameHook<MatchCommandFn> g_matchCommandHook("MatchCommand");
bool g_ownWindow = false;

CommandReaderRule::Command CellsOf(const void* command)
{
	return {
		FieldAt<const CommandReaderRule::Cell*>(command, GameOffsets::kCommandCells),
		FieldAt<const CommandReaderRule::Cell*>(command, GameOffsets::kCommandCellsEnd)
	};
}

CommandReaderRule::Command Rotation(int set, int index)
{
	return CellsOf(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRotationCommands +
		set * GameOffsets::kRotationSetStride + index * GameOffsets::kRotationStride)));
}

int __fastcall HookedMatchCommand(void*, void*, const void* command, const Position* position, const Options* options)
{
	const CommandReaderRule::Request request = {
		options->mirrored != 0,
		(std::max)(options->lastDelay != 0 ? kLastDelay : 0, options->longDelay),
		&Rotation,
		{ g_ownWindow }
	};
	const auto* const entries = FieldAt<const CommandReaderRule::Entry*>(position->ring, GameOffsets::kInputRingEntries);

	return CommandReaderRule::Matches(CellsOf(command), CommandReaderRule::Cursor(entries, position->index), request);
}

}

bool EngineRules::SetCommandReader(bool active)
{
	return g_matchCommandHook.SwitchRva(GameOffsets::kFnMatchCommand, &HookedMatchCommand, active);
}

bool EngineRules::SetCommandOwnWindow(bool active)
{
	g_ownWindow = active;
	return true;
}
