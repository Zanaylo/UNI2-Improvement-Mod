#include "Training/Setups/TrainingSetups.h"

#include "Core/Text/TrKey.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Engine/SaveData.h"
#include "Game/Menus/TrainingMenu.h"
#include "Game/Replays/ReplayState.h"
#include "Training/Dummy/DummyScript.h"
#include "Training/Dummy/PlayerControl.h"

#include <atomic>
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

constexpr uintptr_t kExtraGlobals[] = {
	GameOffsets::kTrainingBattleSpeed,
	GameOffsets::kTrainingVsMessage,
	GameOffsets::kTrainingQuickRestart,
	GameOffsets::kTrainingExtraOption,
};

constexpr size_t kExtraCount = sizeof(kExtraGlobals) / sizeof(kExtraGlobals[0]);
constexpr size_t kBlockHeaderBytes = 2 * sizeof(uint32_t);
constexpr size_t kBlockValueBytes = GameOffsets::kTrainingSettingsBytes - kBlockHeaderBytes;
constexpr int kRecordingTextBytes = 64 * 1024;
constexpr int kParseErrorBytes = 160;
constexpr uint32_t kAllRecoveryGroundAndAir = 3;
constexpr uint32_t kQuickRecoveryEnabled = 1;
constexpr uint32_t kSceneBattle = 1;

std::atomic<bool> g_pendingReset{ false };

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

bool ReadExtras(std::vector<uint32_t>& out)
{
	out.clear();
	out.reserve(kExtraCount);

	for (const uintptr_t rva : kExtraGlobals)
	{
		uint32_t value = 0;

		if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), value))
			return false;

		out.push_back(value);
	}

	return true;
}

bool WriteExtras(const std::vector<uint32_t>& values)
{
	if (values.empty())
		return true;

	const size_t count = values.size() < kExtraCount ? values.size() : kExtraCount;

	for (size_t index = 0; index < count; ++index)
	{
		if (!TryWriteDword(reinterpret_cast<void*>(RvaToAddress(kExtraGlobals[index])), values[index]))
			return false;
	}

	if (count > 1)
	{
		uint32_t side = 0;

		if (TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kPlayerSideIndex)), side) && side < 2)
		{
			const uintptr_t live = RvaToAddress(GameOffsets::kTrainingVsMessageLive) +
				static_cast<uintptr_t>(side) * GameOffsets::kTrainingVsMessageLiveStride;
			TryWriteDword(reinterpret_cast<void*>(live), values[1]);
		}
	}

	return true;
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

void ClearRecordingSlot(int slot)
{
	const uintptr_t container = RvaToAddress(GameOffsets::kRecorderContainer);
	const uintptr_t record = container + GameOffsets::kRecorderTakeTable +
		static_cast<uintptr_t>(slot) * GameOffsets::kRecorderTakeStride;

	TryWriteDword(reinterpret_cast<void*>(record + GameOffsets::kRecorderTakeLength), 0);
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
		{
			ClearRecordingSlot(slot);
			continue;
		}

		char error[kParseErrorBytes] = {};

		if (!DummyScript::Parse(recording.c_str(), error, kParseErrorBytes))
		{
			LOG("Training setups: slot %d was not written, its recording did not read back: %s", slot + 1, error);
			ClearRecordingSlot(slot);
			continue;
		}

		written += DummyScript::WriteToSlot(slot) ? 1 : 0;
	}

	return written;
}

bool IsTrainingMenuOpen()
{
	uint32_t instance = 0;
	return TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kTrainingMenuInstance)), instance) &&
		instance != 0;
}

void SyncLiveTrainingGlobals()
{
	const uintptr_t block = BlockAddress();
	uint32_t restart = 0;

	if (TryReadDword(reinterpret_cast<const void*>(block + GameOffsets::kTrainingBlockRestart), restart))
		TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kTrainingRestartActive)), restart);

	TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kTrainingLifeRefresh)), 1);
	TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kTrainingDummyRecReset)), 0);

	int32_t allRecovery = -1;
	uint32_t throwRecovery = 0;
	uint32_t airRecovery = 0;
	uint32_t downRecovery = 0;
	uint32_t quickRecovery = 0;

	if (TryReadDword(reinterpret_cast<const void*>(block + GameOffsets::kTrainingBlockAirRecovery), airRecovery) &&
		TryReadDword(reinterpret_cast<const void*>(block + GameOffsets::kTrainingBlockDownRecovery), downRecovery) &&
		TryReadDword(reinterpret_cast<const void*>(block + GameOffsets::kTrainingBlockQuickRecovery), quickRecovery) &&
		TryReadDword(reinterpret_cast<const void*>(block + GameOffsets::kTrainingBlockThrowRecovery), throwRecovery) &&
		TryReadMemory(&allRecovery, reinterpret_cast<const void*>(block + GameOffsets::kTrainingBlockAllRecovery),
			sizeof(allRecovery)))
	{
		if (allRecovery >= 0)
		{
			const uint32_t all = static_cast<uint32_t>(allRecovery);
			airRecovery = all;
			downRecovery = all;
			quickRecovery = all == kAllRecoveryGroundAndAir ? kQuickRecoveryEnabled : all;
		}

		TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kLiveRecoveryAir)), airRecovery);
		TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kLiveRecoveryDown)), downRecovery);
		TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kLiveRecoveryThrow)), throwRecovery);
		TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kLiveRecoveryQuick)), quickRecovery);
	}

	uint32_t enemyStatus = 0;
	uint32_t side = 0;

	if (TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kEnemyStatus)), enemyStatus) &&
		enemyStatus != GameOffsets::kEnemyStatusController &&
		TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kPlayerSideIndex)), side) && side < 2)
	{
		const uintptr_t dummyOffset = static_cast<uintptr_t>(side == 0 ? 1 : 0) * sizeof(uint32_t);
		uint32_t padSlot = GameOffsets::kInputPadSlotNone;

		if (TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kInputPadSlots) + dummyOffset), padSlot) &&
			padSlot != GameOffsets::kInputPadSlotNone)
		{
			TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kInputPadSlots) + dummyOffset),
				GameOffsets::kInputPadSlotNone);
			TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kNetplayPadOwnerA) + dummyOffset), 0);
		}
	}
}

void TriggerTrainingReset()
{
	uint32_t sceneId = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kSceneId)), sceneId) ||
		sceneId != kSceneBattle)
	{
		return;
	}

	SyncLiveTrainingGlobals();
	TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kSceneRequest)), 1);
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

	if (!setup.extras.empty() && setup.extras.size() != kExtraCount)
		return TrKey("This code was made by another version of the mod.");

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
			kBlockValueBytes) ||
		!ReadExtras(setup.extras))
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
		kBlockValueBytes) || !WriteExtras(setup.extras))
	{
		outError = TrKey("The game's training settings could not be written.");
		return false;
	}

	SaveData::MarkDirty();

	int recordings = 0;

	if (setup.scope == TrainingSetup::Scope::Pair)
	{
		recordings = WriteRecordings(setup);

		if (!WritePair(setup.pair))
		{
			outError = TrKey("The reversal actions could not be written.");
			return false;
		}
	}

	SyncLiveTrainingGlobals();

	// If the native training pause menu is open, closing it runs slot2 and overwrites globals unless slot1 reloads it first.
	if (IsTrainingMenuOpen())
	{
		TrainingMenu::RequestReloadFromGlobals();
		g_pendingReset.store(true);
	}
	else
	{
		g_pendingReset.store(false);
		TriggerTrainingReset();
	}

	if (setup.scope == TrainingSetup::Scope::Pair)
		LOG("Training setups: pair settings applied, %d recording(s) written", recordings);
	else
		LOG("Training setups: general settings applied");

	return true;
}

void TrainingSetups::Tick()
{
	if (!g_pendingReset.load())
		return;

	if (BlockedReason() != nullptr)
	{
		g_pendingReset.store(false);
		return;
	}

	if (IsTrainingMenuOpen())
		return;

	g_pendingReset.store(false);
	TriggerTrainingReset();
}
