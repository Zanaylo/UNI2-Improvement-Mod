#include "Network/Spectate/SpectateMatch.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/MatchBlock.h"
#include "Game/Stages/BgCeiling.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Stages/StageLibrary.h"
#include "Network/ModHandshake.h"
#include "Game/Engine/CodeSignatures.h"

#include <Windows.h>

#include <cstring>
#include <vector>

namespace {

typedef void(__cdecl* MatchSetupFn)();

constexpr int kStageSlot = MatchBlock::kStageSlot;
constexpr int kSlotsPerSide = MatchBlock::kSlotsPerSide;
constexpr int kFallbackStage = 1;


int32_t ReadInt(uintptr_t rva)
{
	uint32_t value = 0;
	TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), value);

	return static_cast<int32_t>(value);
}

uint8_t ReadByte(uintptr_t rva)
{
	uint8_t value = 0;
	TryReadMemory(&value, reinterpret_cast<const void*>(RvaToAddress(rva)), sizeof(value));

	return value;
}

bool WriteInt(uintptr_t rva, int32_t value)
{
	return TryWriteDword(reinterpret_cast<void*>(RvaToAddress(rva)), static_cast<uint32_t>(value));
}

bool ReadBlock(void* out, uintptr_t rva, size_t size)
{
	return TryReadMemory(out, reinterpret_cast<const void*>(RvaToAddress(rva)), size);
}

bool WriteBlock(const void* in, uintptr_t rva, size_t size)
{
	return TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(rva)), in, size);
}


int PlayableStage(int stage)
{
	const uintptr_t* const table = reinterpret_cast<const uintptr_t*>(BgCeiling::RecordTable());

	if (table == nullptr || stage <= 0 || stage >= BgCeiling::Numbers())
		return kFallbackStage;

	uintptr_t record = 0;

	if (!TryReadMemory(&record, table + stage, sizeof(record)) || record == 0)
		return kFallbackStage;

	return stage;
}

int SlotNamed(const char* name)
{
	if (name[0] == 0)
		return kFallbackStage;

	std::vector<StageLibrary::Entry> entries;
	StageLibrary::Snapshot(entries);

	for (const StageLibrary::Entry& entry : entries)
	{
		if (entry.shown && entry.name == name)
			return entry.slot;
	}

	return kFallbackStage;
}

int LocalStage(const SpectateMatch::Snapshot& in)
{
	const int stage = in.block[kStageSlot];

	return PlayableStage(StageLibrary::IsGameStage(stage) ? stage : SlotNamed(in.stageName));
}

int HostStage()
{
	const int hostPick = ReadInt(GameOffsets::kStageLocalPick);
	const bool hostPickShown = ReadByte(GameOffsets::kStageSyncOption) != 0 &&
		ReadByte(GameOffsets::kOnlineMatchFlag) != 0 && hostPick > 0;

	return hostPickShown ? hostPick : ReadInt(GameOffsets::kBgPendingNumber);
}

bool RunRankSetup()
{
	__try
	{
		reinterpret_cast<MatchSetupFn>(CodeSignatures::Address(GameOffsets::kFnRankMatchSetup))();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	return true;
}

bool RunSetup(const int32_t* values)
{
	MatchBlock::Block block = {};
	memcpy(block.values, values, sizeof(block.values));

	return RunRankSetup() && MatchBlock::Apply(block);
}

}

bool SpectateMatch::Capture(Snapshot& out)
{
	memset(&out, 0, sizeof(out));

	if (!ReadBlock(out.records, GameOffsets::kMatchRecords, sizeof(out.records)) ||
		!ReadBlock(out.room, GameOffsets::kRoomSettings, sizeof(out.room)))
	{
		return false;
	}

	const MatchBlock::Block block = MatchBlock::Capture();
	memcpy(out.block, block.values, sizeof(out.block));

	out.localSide = ReadInt(GameOffsets::kMatchLocalSide);
	out.remoteSide = ReadInt(GameOffsets::kMatchRemoteSide);
	out.seed = ReadInt(GameOffsets::kMatchSeedCounter);
	out.settingsWin = ReadByte(GameOffsets::kMatchSettingsWin);

	ModHandshake::DescribeData(GamePatches::BootIndex(), out.patch, sizeof(out.patch));
	ResolveStage(out);

	return true;
}

void SpectateMatch::ResolveStage(Snapshot& snapshot)
{
	const int stage = HostStage();

	snapshot.block[kStageSlot] = stage;
	memset(snapshot.stageName, 0, sizeof(snapshot.stageName));

	StageLibrary::Entry entry = {};

	if (StageLibrary::IsGameStage(stage) || !StageLibrary::Of(StageLibrary::IdForSlot(stage), entry))
		return;

	strncpy_s(snapshot.stageName, entry.name.c_str(), _TRUNCATE);
}

void SanitiseText(char* text, size_t size)
{
	if (text == nullptr || size == 0)
		return;

	text[size - 1] = 0;

	for (size_t i = 0; i < size && text[i] != 0; ++i)
	{
		const unsigned char c = static_cast<unsigned char>(text[i]);

		if (c < 0x20 || c == 0x7f)
			text[i] = ' ';
	}
}

bool IsValidSnapshot(const SpectateMatch::Snapshot& in)
{
	const bool validSides = (in.localSide == 0 || in.localSide == 1) &&
		(in.remoteSide == 0 || in.remoteSide == 1) &&
		in.localSide != in.remoteSide;

	return validSides && in.settingsWin <= 1;
}

bool SpectateMatch::Apply(const Snapshot& in)
{
	if (!IsValidSnapshot(in))
	{
		LOG("SpectateMatch: rejected malformed match snapshot (sides %d/%d, win %u)", in.localSide, in.remoteSide,
			static_cast<unsigned>(in.settingsWin));
		return false;
	}

	Snapshot copy = in;
	SanitiseText(copy.stageName, sizeof(copy.stageName));
	SanitiseText(copy.patch, sizeof(copy.patch));

	const int stage = LocalStage(copy);

	if (stage != in.block[kStageSlot])
		LOG("SpectateMatch: the host's stage %d '%s' plays as stage %d here", in.block[kStageSlot], copy.stageName, stage);

	copy.block[kStageSlot] = stage;

	if (!WriteBlock(copy.room, GameOffsets::kRoomSettings, sizeof(copy.room)) ||
		!WriteBlock(copy.records, GameOffsets::kMatchRecords, sizeof(copy.records)) ||
		!WriteBlock(&copy.settingsWin, GameOffsets::kMatchSettingsWin, sizeof(copy.settingsWin)) ||
		!WriteInt(GameOffsets::kMatchLocalSide, copy.localSide) ||
		!WriteInt(GameOffsets::kMatchRemoteSide, copy.remoteSide) ||
		!WriteInt(GameOffsets::kMatchKind, GameOffsets::kMatchKindRank) ||
		!WriteInt(GameOffsets::kMatchSeedCounter, copy.seed))
	{
		LOG("SpectateMatch: the match records could not be written");
		return false;
	}

	if (!RunSetup(copy.block))
	{
		LOG("SpectateMatch: the game's match setup faulted");
		return false;
	}

	WriteInt(GameOffsets::kStageLocalPick, stage);
	WriteInt(GameOffsets::kMatchLocalSide, GameOffsets::kMatchSpectatorSide);

	LOG("SpectateMatch: match applied, characters %d and %d, stage %d, data %s", copy.block[0], copy.block[kSlotsPerSide],
		stage, copy.patch);
	return true;
}

int SpectateMatch::StageOf(const Snapshot& snapshot)
{
	return snapshot.block[kStageSlot];
}

const char* SpectateMatch::StageNameOf(const Snapshot& snapshot)
{
	return snapshot.stageName;
}

const char* SpectateMatch::PatchOf(const Snapshot& snapshot)
{
	return snapshot.patch;
}
