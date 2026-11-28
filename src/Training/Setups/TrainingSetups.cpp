#include "Training/Setups/TrainingSetups.h"

#include "Core/Text/TrKey.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Engine/SaveData.h"
#include "Game/Replays/ReplayState.h"
#include "Training/Dummy/DummyScript.h"
#include "Training/Dummy/PlayerControl.h"

#include <vector>

namespace {

struct PairArray
{
	uintptr_t rva;
	int count;
};

constexpr PairArray kPairArrays[] = {
	{ GameOffsets::kReversalMoves, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kReversalEnabled, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kReversalDelays, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kReversalOwners, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kReversalMoveNames, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kGuardReversalMoves, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kGuardReversalEnabled, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kGuardReversalDelays, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kGuardReversalOwners, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kGuardReversalMoveNames, GameOffsets::kReversalSlotCount },
	{ GameOffsets::kRecorderSlotActive, GameOffsets::kRecorderSlotCount },
};

constexpr size_t kBlockHeaderBytes = 2 * sizeof(uint32_t);
constexpr size_t kBlockValueBytes = GameOffsets::kTrainingSettingsBytes - kBlockHeaderBytes;
constexpr int kRecordingTextBytes = 64 * 1024;
constexpr int kParseErrorBytes = 160;

static_assert(TrainingSetup::kRecordingSlots == GameOffsets::kRecorderSlotCount,
	"a setup holds one recording per game slot");

size_t PairValueCount()
{
	size_t count = 0;

	for (const PairArray& array : kPairArrays)
		count += static_cast<size_t>(array.count);

	return count;
}

uintptr_t BlockAddress()
{
	return RvaToAddress(GameOffsets::kTrainingSettingsBlock);
}

bool ReadBlockVersion(uint32_t& outVersion)
{
	uint32_t size = 0;
	const uintptr_t block = BlockAddress();

	return TryReadDword(reinterpret_cast<const void*>(block), outVersion) &&
		TryReadDword(reinterpret_cast<const void*>(block + sizeof(uint32_t)), size) &&
		size == GameOffsets::kTrainingSettingsBytes;
}

bool ReadPair(std::vector<uint32_t>& out)
{
	out.clear();
	out.reserve(PairValueCount());

	for (const PairArray& array : kPairArrays)
	{
		const uintptr_t base = RvaToAddress(array.rva);

		for (int index = 0; index < array.count; ++index)
		{
			uint32_t value = 0;

			if (!TryReadDword(reinterpret_cast<const void*>(base + index * sizeof(uint32_t)), value))
				return false;

			out.push_back(value);
		}
	}

	return true;
}

bool WritePair(const std::vector<uint32_t>& values)
{
	size_t next = 0;

	for (const PairArray& array : kPairArrays)
	{
		const uintptr_t base = RvaToAddress(array.rva);

		for (int index = 0; index < array.count; ++index)
		{
			if (!TryWriteDword(reinterpret_cast<void*>(base + index * sizeof(uint32_t)), values[next++]))
				return false;
		}
	}

	return true;
}

void ReadRecordings(TrainingSetup::Setup& out)
{
	std::vector<char> text(kRecordingTextBytes);

	for (int slot = 0; slot < TrainingSetup::kRecordingSlots; ++slot)
	{
		if (DummyScript::ReadFromSlot(slot, text.data(), kRecordingTextBytes))
			out.recordings[slot] = text.data();
	}
}

int WriteRecordings(const TrainingSetup::Setup& setup)
{
	int written = 0;

	for (int slot = 0; slot < TrainingSetup::kRecordingSlots; ++slot)
	{
		const std::string& recording = setup.recordings[slot];

		if (recording.empty())
			continue;

		char error[kParseErrorBytes] = {};

		if (!DummyScript::Parse(recording.c_str(), error, kParseErrorBytes))
		{
			LOG("Training setups: slot %d was not written, its recording did not read back: %s", slot + 1, error);
			continue;
		}

		written += DummyScript::WriteToSlot(slot) ? 1 : 0;
	}

	return written;
}

bool SamePair(const TrainingSetup::Setup& setup)
{
	int home = -1;
	int dummy = -1;
	TrainingSetups::CurrentPair(home, dummy);

	return setup.homeChara == home && setup.dummyChara == dummy;
}

const char* RefusalFor(const TrainingSetup::Setup& setup)
{
	uint32_t version = 0;

	if (!ReadBlockVersion(version) || setup.blockVersion != version || setup.block.size() != kBlockValueBytes)
		return TrKey("This code is from another version of the game.");

	if (setup.scope != TrainingSetup::Scope::Pair)
		return nullptr;

	if (setup.pair.size() != PairValueCount())
		return TrKey("This code was made by another version of the mod.");

	if (!SamePair(setup))
		return TrKey("This setup is for another pair of characters.");

	return nullptr;
}

}

const char* TrainingSetups::BlockedReason()
{
	if (!IsMeasuredGameBuild())
		return TrKey("Off on this copy of the game.");

	if (OnlineState::IsOnline())
		return TrKey("Not available online.");

	if (ReplayState::IsPlaying())
		return TrKey("Not available in a replay.");

	if (!GameState::IsTrainingBattle() || !GameState::AllowsTrainingTools())
		return TrKey("Open Training mode to use this.");

	uint32_t version = 0;

	if (!ReadBlockVersion(version) || version != GameOffsets::kTrainingSettingsVersion)
		return TrKey("The game's training settings are in a format this mod does not know.");

	return nullptr;
}

void TrainingSetups::CurrentPair(int& outHomeChara, int& outDummyChara)
{
	outHomeChara = GameState::GetLoadedCharacter(PlayerControl::GetHomeSide());
	outDummyChara = GameState::GetLoadedCharacter(PlayerControl::GetDummySide());
}

bool TrainingSetups::Capture(TrainingSetup::Scope scope, TrainingSetup::Setup& out, const char*& outError)
{
	outError = BlockedReason();

	if (outError != nullptr)
		return false;

	TrainingSetup::Setup setup;
	setup.scope = scope;
	setup.block.resize(kBlockValueBytes);

	if (!ReadBlockVersion(setup.blockVersion) ||
		!TryReadMemory(setup.block.data(), reinterpret_cast<const void*>(BlockAddress() + kBlockHeaderBytes),
			kBlockValueBytes))
	{
		outError = TrKey("The game's training settings could not be read.");
		return false;
	}

	if (scope == TrainingSetup::Scope::Pair)
	{
		CurrentPair(setup.homeChara, setup.dummyChara);

		if (!ReadPair(setup.pair))
		{
			outError = TrKey("The reversal actions could not be read.");
			return false;
		}

		ReadRecordings(setup);
	}

	out = setup;
	return true;
}

bool TrainingSetups::Apply(const TrainingSetup::Setup& setup, const char*& outError)
{
	outError = BlockedReason();

	if (outError != nullptr)
		return false;

	outError = RefusalFor(setup);

	if (outError != nullptr)
		return false;

	if (!TryWriteMemory(reinterpret_cast<void*>(BlockAddress() + kBlockHeaderBytes), setup.block.data(),
		kBlockValueBytes))
	{
		outError = TrKey("The game's training settings could not be written.");
		return false;
	}

	SaveData::MarkDirty();

	if (setup.scope != TrainingSetup::Scope::Pair)
	{
		LOG("Training setups: general settings applied");
		return true;
	}

	const int recordings = WriteRecordings(setup);

	if (!WritePair(setup.pair))
	{
		outError = TrKey("The reversal actions could not be written.");
		return false;
	}

	LOG("Training setups: pair settings applied, %d recording(s) written", recordings);
	return true;
}
