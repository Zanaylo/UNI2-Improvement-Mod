#include "Training/SaveStates/TrainingSaveStates.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Menus/TrainingMenu.h"
#include "Hooks/GameHook.h"
#include "Network/OnlineTrainingBattle.h"
#include "Training/FrameStepper.h"
#include "Training/Meter/FrameMeter.h"
#include "Training/SaveStates/LoadStateCountdown.h"
#include "Training/SaveStates/RecordingState.h"
#include "Training/SaveStates/ResetTimer.h"
#include "Training/SaveStates/SaveStateBlob.h"
#include "Training/SaveStates/MatchCountdown.h"

#include <Windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr uint32_t kNativeSaveCommand = 1;
constexpr uint32_t kNativeLoadCommand = 2;
constexpr char kFolderRelative[] = "Training\\SaveStates";
constexpr uint32_t kMinHeapPointer = 0x10000u;
constexpr uint32_t kMaxPatterns = 8192u;
constexpr uint32_t kMaxFrames = 4096u;
constexpr int kHa6BankAnchorCount = 12;
constexpr uint32_t kSubObjSerializedBytes = 0x41u;
constexpr uint32_t kSubObjAssetBufOffset = 0x3du;
constexpr uintptr_t kCharaChildSlotsOffset = 0x7e4u;
constexpr int kCharaChildSlotCount = 32;
constexpr uintptr_t kObjChildVecTagOffset = 0x3fcu;
constexpr uintptr_t kObjChildVecBeginOffset = 0x400u;
constexpr uintptr_t kObjChildVecEndOffset = 0x404u;
constexpr uint32_t kMaxObjChildPointers = 256u;
constexpr uint32_t kTrackedSlotHeaderBackOffset = 0x0du;
constexpr uintptr_t kTrackedSlotOwnerOffset = 0x10u;

struct FieldBinding
{
	uintptr_t objectOffset;
	uint32_t bufferOffset;
};

constexpr FieldBinding kSlotPointerFields[] = {
	{ 0x3d8, 0x0f5 },
	{ 0x3dc, 0x0f9 },
	{ 0x3e0, 0x0fd },
	{ 0x3ec, 0x101 },
	{ 0x3f4, 0x106 },
	{ 0x3f8, 0x10a },
	{ 0x40c, 0x10e },
};

constexpr FieldBinding kDirectAssetFields[] = {
	{ 0x65c, 0x144 },
	{ 0x660, 0x148 },
	{ 0x664, 0x14c },
};

constexpr uint32_t kBufOffPattern = 0x138;
constexpr uint32_t kBufOffFrame = 0x13c;
constexpr uint32_t kBufOffFrameExtra = 0x140;

struct CaptureState
{
	bool active = false;
	uint8_t* base = nullptr;
	size_t maxBytes = 0;
	uintptr_t gameBase = 0;
	uintptr_t gameEnd = 0;
	uintptr_t charaBase = 0;
	uintptr_t effectBase = 0;
	uintptr_t commonObj = 0;
	SaveStateBlob::Anchors anchors = {};
	std::vector<SaveStateBlob::Relocation> relocations;
	int unresolvedHeapPointers = 0;
	const void* lastBattleObject = nullptr;
	const uint8_t* lastBattleObjectEnd = nullptr;
};

struct SlotEntry
{
	bool hasDiskFile = false;
	bool hasDiskSnapshot = false;
	bool hasSessionData = false;
	uint64_t sessionId = 0;
	SaveStateBlob::Snapshot diskSnapshot;
	std::vector<uint8_t> sessionData;
	RecordingState recording;
};

struct SaveJob
{
	int p1 = -1;
	int p2 = -1;
	int slot = 0;
	SaveStateBlob::Snapshot snapshot;
};

struct ScanJob
{
	uint64_t sessionId = 0;
	int p1 = -1;
	int p2 = -1;
	uint32_t buildStamp = 0;
};

typedef int(__stdcall* SerializeBattleStateFn)(int mode, uint8_t* buffer, int unused);
typedef int(__fastcall* SerializeCharaFn)(uint8_t* buffer, void* chara);
typedef int(__fastcall* SerializeBattleObjectFn)(uint8_t* buffer, void* object);
typedef int(__fastcall* SerializeActiveObjectTableFn)(void* table, void* unused, uint8_t* buffer);
typedef int(__fastcall* SerializeEffectListFn)(void* list, void* unused, uint8_t* buffer, uint8_t* seen);
typedef int(__fastcall* SerializeHitRecordFn)(uint8_t* buffer, void* entry);
typedef int(__fastcall* SerializeTrackedSlotDataFn)(void* slotData, void* unused, uint8_t* buffer);
typedef int(__stdcall* DeserializeHudOverlayFn)(uint8_t* buffer);
typedef void(__fastcall* ApplyDummySettingsFn)(int side, int keepSlot);
typedef int(__fastcall* DeserializePaniManagerFn)(void* manager, void* unused, uint8_t* buffer);
typedef int(__fastcall* DeserializePaniAnimeFn)(void* anime, void* unused, uint8_t* buffer, uint8_t flag);

GameHook<SerializeBattleStateFn> g_serializeStateHook("SerializeBattleState");
GameHook<SerializeCharaFn> g_serializeCharaHook("SerializeChara");
GameHook<SerializeBattleObjectFn> g_serializeObjectHook("SerializeBattleObject");
GameHook<SerializeActiveObjectTableFn> g_serializeActiveObjectTableHook("SerializeActiveObjectTable");
GameHook<SerializeEffectListFn> g_serializeEffectListHook("SerializeEffectList");
GameHook<SerializeHitRecordFn> g_serializeHitRecordHook("SerializeHitRecord");
GameHook<SerializeTrackedSlotDataFn> g_serializeTrackedSlotDataHook("SerializeTrackedSlotData");
GameHook<DeserializeHudOverlayFn> g_deserializeHudOverlayHook("DeserializeHudOverlay");
GameHook<DeserializePaniManagerFn> g_deserializePaniManagerHook("DeserializePaniManager");
GameHook<DeserializePaniAnimeFn> g_deserializePaniAnimeHook("DeserializePaniAnime");
GameHook<ApplyDummySettingsFn> g_applyDummySettingsHook("ApplyDummySettings");

bool g_installed = false;
bool g_hooksEnabled = true;
std::atomic<int> g_selectedSlot{ 0 };
std::atomic<uint32_t> g_slotPresentMask{ 0 };
std::atomic<int> g_pendingAutoActivateSlot{ -1 };
CaptureState g_capture;
thread_local uint32_t t_activePaniOwner = 0;

std::mutex g_mutex;
int g_matchP1 = -1;
int g_matchP2 = -1;
SaveStateBlob::Anchors g_matchAnchors = {};
uint64_t g_sessionId = 0;
bool g_matchScanDone = false;
bool g_userTouchedSlot = false;
SlotEntry g_slots[TrainingSaveStates::kSlotCount];
RecordingState g_nativeRecording;
bool g_nativeLoadRunning = false;
LoadStateCountdown g_loadCountdown;

std::mutex g_ioMutex;
std::condition_variable g_ioCv;
std::vector<SaveJob> g_saveQueue;
bool g_hasPendingScan = false;
ScanJob g_pendingScan = {};
bool g_ioWorkerStarted = false;

bool IsStandbyActive()
{
	uint8_t flag = 0;
	return TryReadMemory(&flag, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kTrainingStandbyFlag)),
		sizeof(flag)) && flag != 0;
}

bool TriggerNativeCommand(uint32_t command)
{
	if (!TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kTrainingSaveStatePending)), 1u))
		return false;

	return TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kTrainingSaveStateCommand)), command);
}

void ReloadHeldState()
{
	if (g_loadCountdown.BeginReload(g_selectedSlot.load()) && !TriggerNativeCommand(kNativeLoadCommand))
		g_loadCountdown.Forget();
}

void CountDownLoadedState()
{
	const FrameMeter::AutoPauseConfig config = FrameMeter::GetAutoPause();
	const bool enabled = ResetTimer::TakeLoadFromReset() ? config.countdownOnReset : config.countdownOnLoadState;
	const int frames = g_loadCountdown.OnStateLoaded(enabled, config.resumeDelayFrames,
		g_selectedSlot.load());

	ResetTimer::OnStateLoaded();
	MatchCountdown::Start(frames, &ReloadHeldState);
}

uint8_t* NativeSaveBuffer()
{
	return reinterpret_cast<uint8_t*>(RvaToAddress(GameOffsets::kTrainingSaveStateBuffer));
}

bool IsTrainingSaveActiveFlagSet()
{
	uint8_t flag = 0;
	return TryReadMemory(&flag, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kTrainingSaveStateActiveFlag)),
		sizeof(flag)) && flag != 0;
}

uint32_t ReadDwordOrZero(uintptr_t address)
{
	uint32_t value = 0;
	TryReadDword(reinterpret_cast<const void*>(address), value);
	return value;
}

void UpdateSlotMaskLocked()
{
	uint32_t mask = 0;
	for (int i = 0; i < TrainingSaveStates::kSlotCount; ++i)
	{
		if (g_slots[i].hasSessionData || g_slots[i].hasDiskFile)
			mask |= (1u << i);
	}
	g_slotPresentMask.store(mask, std::memory_order_release);
}

bool CaptureLiveAnchors(SaveStateBlob::Anchors& out)
{
	memset(&out, 0, sizeof(out));

	const uintptr_t chara0 = RvaToAddress(GameOffsets::kCharaArrayBase);
	const uintptr_t chara1 = chara0 + GameOffsets::kPlayerDataSize;
	const uintptr_t common = RvaToAddress(GameOffsets::kCommonBattleObject);

	out.ptrs[0] = ReadDwordOrZero(chara0 + GameOffsets::kPlayerDataPaletteTable);
	out.ptrs[1] = ReadDwordOrZero(chara1 + GameOffsets::kPlayerDataPaletteTable);
	out.ptrs[2] = ReadDwordOrZero(common + GameOffsets::kPlayerDataPaletteTable);
	out.ptrs[3] = ReadDwordOrZero(chara0 + GameOffsets::kPlayerDataPaletteTableAlt);
	out.ptrs[4] = ReadDwordOrZero(chara1 + GameOffsets::kPlayerDataPaletteTableAlt);
	out.ptrs[5] = ReadDwordOrZero(chara0 + 0x664);
	out.ptrs[6] = ReadDwordOrZero(chara1 + 0x664);
	out.ptrs[7] = ReadDwordOrZero(common + 0x664);
	out.ptrs[8] = ReadDwordOrZero(chara0 + 0x76c);
	out.ptrs[9] = ReadDwordOrZero(chara1 + 0x76c);
	out.ptrs[10] = ReadDwordOrZero(common + GameOffsets::kPlayerDataPaletteTableAlt);
	out.ptrs[11] = ReadDwordOrZero(common + 0x76c);
	out.ptrs[12] = ReadDwordOrZero(chara0 + GameOffsets::kPlayerDataSubObjAsset);
	out.ptrs[13] = ReadDwordOrZero(chara1 + GameOffsets::kPlayerDataSubObjAsset);
	out.ptrs[14] = ReadDwordOrZero(common + GameOffsets::kPlayerDataSubObjAsset);

	return out.ptrs[0] >= kMinHeapPointer && out.ptrs[1] >= kMinHeapPointer &&
		out.ptrs[12] >= kMinHeapPointer && out.ptrs[13] >= kMinHeapPointer &&
		out.ptrs[14] >= kMinHeapPointer;
}

bool QuickAnchorsMatchLocked(int p1, int p2)
{
	if (p1 != g_matchP1 || p2 != g_matchP2)
		return false;

	const uintptr_t chara0 = RvaToAddress(GameOffsets::kCharaArrayBase);
	const uintptr_t chara1 = chara0 + GameOffsets::kPlayerDataSize;

	return ReadDwordOrZero(chara0 + GameOffsets::kPlayerDataPaletteTable) == g_matchAnchors.ptrs[0] &&
		ReadDwordOrZero(chara1 + GameOffsets::kPlayerDataPaletteTable) == g_matchAnchors.ptrs[1] &&
		ReadDwordOrZero(chara0 + GameOffsets::kPlayerDataSubObjAsset) == g_matchAnchors.ptrs[12] &&
		ReadDwordOrZero(chara1 + GameOffsets::kPlayerDataSubObjAsset) == g_matchAnchors.ptrs[13];
}

bool AnchorsChanged(const SaveStateBlob::Anchors& a, const SaveStateBlob::Anchors& b)
{
	return a.ptrs[0] != b.ptrs[0] || a.ptrs[1] != b.ptrs[1] ||
		a.ptrs[12] != b.ptrs[12] || a.ptrs[13] != b.ptrs[13] || a.ptrs[14] != b.ptrs[14];
}

bool LiveHudOverlaySlotsReady()
{
	const uintptr_t base = RvaToAddress(GameOffsets::kHudOverlaySlots);
	for (int i = 0; i < GameOffsets::kHudOverlaySlotCount; ++i)
	{
		if (ReadDwordOrZero(base + static_cast<uintptr_t>(i) * 4u) < kMinHeapPointer)
			return false;
	}
	return true;
}

int FindAnchorIndex(const SaveStateBlob::Anchors& anchors, uint32_t value)
{
	if (value < kMinHeapPointer)
		return -1;

	for (int i = 0; i < SaveStateBlob::kAssetAnchorCount; ++i)
	{
		if (anchors.ptrs[i] == value)
			return i;
	}

	return -1;
}

bool ScanDwordRange(uintptr_t begin, uint32_t count, uint32_t target, uint32_t& outIndex)
{
	__try
	{
		const uint32_t* const ptrs = reinterpret_cast<const uint32_t*>(begin);
		for (uint32_t i = 0; i < count; ++i)
		{
			if (ptrs[i] == target)
			{
				outIndex = i;
				return true;
			}
		}
		return false;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

bool ScanFrameInPatternArray(uintptr_t patBegin, uint32_t patCount, uint32_t targetFramePtr,
	uint32_t hintFrame, uint32_t& outPatternIndex, uint32_t& outFrameIndex)
{
	__try
	{
		const uint32_t* const pats = reinterpret_cast<const uint32_t*>(patBegin);
		for (uint32_t p = 0; p < patCount; ++p)
		{
			const uint32_t patPtr = pats[p];
			if (patPtr < kMinHeapPointer)
				continue;

			const uint32_t fBegin = *reinterpret_cast<const uint32_t*>(patPtr + 0x30);
			const uint32_t fEnd = *reinterpret_cast<const uint32_t*>(patPtr + 0x34);
			if (fBegin < kMinHeapPointer || fEnd <= fBegin)
				continue;

			const uint32_t fCount = (fEnd - fBegin) >> 2;
			if (fCount > kMaxFrames)
				continue;

			const uint32_t* const frames = reinterpret_cast<const uint32_t*>(fBegin);
			if (hintFrame < fCount && frames[hintFrame] == targetFramePtr)
			{
				outPatternIndex = p;
				outFrameIndex = hintFrame;
				return true;
			}

			for (uint32_t f = 0; f < fCount; ++f)
			{
				if (frames[f] == targetFramePtr)
				{
					outPatternIndex = p;
					outFrameIndex = f;
					return true;
				}
			}
		}
		return false;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

uint32_t ResolveHa6Pattern(uint32_t bankPtr, uint32_t patternIndex)
{
	if (bankPtr < kMinHeapPointer)
		return 0;

	__try
	{
		const uint32_t root = *reinterpret_cast<const uint32_t*>(bankPtr);
		if (root < kMinHeapPointer)
			return 0;

		const uint32_t begin = *reinterpret_cast<const uint32_t*>(root + 4);
		const uint32_t end = *reinterpret_cast<const uint32_t*>(root + 8);
		if (begin < kMinHeapPointer || end <= begin)
			return 0;

		const uint32_t count = (end - begin) >> 2;
		if (patternIndex >= count || count > kMaxPatterns)
			return 0;

		return reinterpret_cast<const uint32_t*>(begin)[patternIndex];
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
}

uint32_t ResolveHa6Frame(uint32_t bankPtr, uint32_t patternIndex, uint32_t frameIndex)
{
	const uint32_t patternPtr = ResolveHa6Pattern(bankPtr, patternIndex);
	if (patternPtr < kMinHeapPointer)
		return 0;

	__try
	{
		const uint32_t begin = *reinterpret_cast<const uint32_t*>(patternPtr + 0x30);
		const uint32_t end = *reinterpret_cast<const uint32_t*>(patternPtr + 0x34);
		if (begin < kMinHeapPointer || end <= begin)
			return 0;

		const uint32_t count = (end - begin) >> 2;
		if (frameIndex >= count || count > kMaxFrames)
			return 0;

		return reinterpret_cast<const uint32_t*>(begin)[frameIndex];
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
}

uint32_t ResolveHa6FrameExtra(uint32_t bankPtr, uint32_t patternIndex, uint32_t frameIndex)
{
	const uint32_t framePtr = ResolveHa6Frame(bankPtr, patternIndex, frameIndex);
	if (framePtr < kMinHeapPointer)
		return 0;

	return ReadDwordOrZero(framePtr + 0x110);
}

const SaveStateBlob::BankResolver kLiveBankResolver = {
	&ResolveHa6Pattern,
	&ResolveHa6Frame,
	&ResolveHa6FrameExtra,
};

bool FindPatternInBank(uint32_t bankPtr, uint32_t targetPatternPtr, uint32_t hintPattern, uint32_t& outPatternIndex)
{
	if (ResolveHa6Pattern(bankPtr, hintPattern) == targetPatternPtr)
	{
		outPatternIndex = hintPattern;
		return true;
	}

	const uint32_t root = ReadDwordOrZero(bankPtr);
	if (root < kMinHeapPointer)
		return false;

	const uint32_t begin = ReadDwordOrZero(root + 4);
	const uint32_t end = ReadDwordOrZero(root + 8);
	if (begin < kMinHeapPointer || end <= begin)
		return false;

	const uint32_t count = (end - begin) >> 2;
	if (count > kMaxPatterns)
		return false;

	return ScanDwordRange(begin, count, targetPatternPtr, outPatternIndex);
}

bool FindFrameInPattern(uint32_t patternPtr, uint32_t targetFramePtr, uint32_t hintFrame, uint32_t& outFrameIndex)
{
	const uint32_t begin = ReadDwordOrZero(patternPtr + 0x30);
	const uint32_t end = ReadDwordOrZero(patternPtr + 0x34);

	if (begin < kMinHeapPointer || end <= begin)
		return false;

	const uint32_t count = (end - begin) >> 2;
	if (count > kMaxFrames)
		return false;

	if (hintFrame < count && ReadDwordOrZero(begin + hintFrame * 4u) == targetFramePtr)
	{
		outFrameIndex = hintFrame;
		return true;
	}

	return ScanDwordRange(begin, count, targetFramePtr, outFrameIndex);
}

bool FindFrameInBank(uint32_t bankPtr, uint32_t targetFramePtr, uint32_t hintPattern, uint32_t hintFrame,
	uint32_t& outPatternIndex, uint32_t& outFrameIndex)
{
	if (ResolveHa6Frame(bankPtr, hintPattern, hintFrame) == targetFramePtr)
	{
		outPatternIndex = hintPattern;
		outFrameIndex = hintFrame;
		return true;
	}

	const uint32_t hintPatPtr = ResolveHa6Pattern(bankPtr, hintPattern);
	if (hintPatPtr >= kMinHeapPointer && FindFrameInPattern(hintPatPtr, targetFramePtr, hintFrame, outFrameIndex))
	{
		outPatternIndex = hintPattern;
		return true;
	}

	const uint32_t root = ReadDwordOrZero(bankPtr);
	if (root < kMinHeapPointer)
		return false;

	const uint32_t begin = ReadDwordOrZero(root + 4);
	const uint32_t end = ReadDwordOrZero(root + 8);
	if (begin < kMinHeapPointer || end <= begin)
		return false;

	const uint32_t count = (end - begin) >> 2;
	if (count > kMaxPatterns)
		return false;

	return ScanFrameInPatternArray(begin, count, targetFramePtr, hintFrame, outPatternIndex, outFrameIndex);
}

bool ScanFrameExtraInBank(uint32_t bankPtr, uint32_t targetExtraPtr,
	uint32_t& outPatternIndex, uint32_t& outFrameIndex)
{
	if (bankPtr < kMinHeapPointer || targetExtraPtr < kMinHeapPointer)
		return false;

	__try
	{
		const uint32_t root = *reinterpret_cast<const uint32_t*>(bankPtr);
		if (root < kMinHeapPointer)
			return false;

		const uint32_t patBegin = *reinterpret_cast<const uint32_t*>(root + 4);
		const uint32_t patEnd = *reinterpret_cast<const uint32_t*>(root + 8);
		if (patBegin < kMinHeapPointer || patEnd <= patBegin)
			return false;

		const uint32_t patCount = (patEnd - patBegin) >> 2;
		if (patCount > kMaxPatterns)
			return false;

		const uint32_t* const pats = reinterpret_cast<const uint32_t*>(patBegin);
		for (uint32_t p = 0; p < patCount; ++p)
		{
			const uint32_t patPtr = pats[p];
			if (patPtr < kMinHeapPointer)
				continue;

			const uint32_t fBegin = *reinterpret_cast<const uint32_t*>(patPtr + 0x30);
			const uint32_t fEnd = *reinterpret_cast<const uint32_t*>(patPtr + 0x34);
			if (fBegin < kMinHeapPointer || fEnd <= fBegin)
				continue;

			const uint32_t fCount = (fEnd - fBegin) >> 2;
			if (fCount > kMaxFrames)
				continue;

			const uint32_t* const frames = reinterpret_cast<const uint32_t*>(fBegin);
			for (uint32_t f = 0; f < fCount; ++f)
			{
				const uint32_t framePtr = frames[f];
				if (framePtr < kMinHeapPointer)
					continue;

				if (*reinterpret_cast<const uint32_t*>(framePtr + 0x110) == targetExtraPtr)
				{
					outPatternIndex = p;
					outFrameIndex = f;
					return true;
				}
			}
		}

		return false;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

bool IsAlignedSlotPointer(uint32_t value)
{
	if (value == g_capture.commonObj)
		return true;

	const uintptr_t charaEnd = g_capture.charaBase +
		static_cast<uintptr_t>(GameOffsets::kCharaArrayCount) * GameOffsets::kPlayerDataSize;

	if (value >= g_capture.charaBase && value < charaEnd &&
		(value - g_capture.charaBase) % GameOffsets::kPlayerDataSize == 0)
	{
		return true;
	}

	const uintptr_t effectEnd = g_capture.effectBase +
		static_cast<uintptr_t>(GameOffsets::kEffectArrayCount) * GameOffsets::kEffectArrayStride;

	return value >= g_capture.effectBase && value < effectEnd &&
		(value - g_capture.effectBase) % GameOffsets::kEffectArrayStride == 0;
}

std::string SlotFilePath(int p1, int p2, int slot)
{
	char name[96] = {};
	sprintf_s(name, "%s\\c%03d_c%03d_slot%02d.u2state", kFolderRelative, p1, p2, slot + 1);
	return GetModRootPath(name);
}

bool WriteFileAtomic(const std::string& path, const std::vector<uint8_t>& bytes)
{
	CreateDirectoryTree(GetModRootPath(kFolderRelative));

	const std::string tempPath = path + ".tmp";
	std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);

	if (!out.is_open())
		return false;

	out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	out.flush();

	if (!out.good())
	{
		out.close();
		DeleteFileA(tempPath.c_str());
		return false;
	}

	out.close();

	if (!MoveFileExA(tempPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
	{
		DeleteFileA(tempPath.c_str());
		return false;
	}

	return true;
}

bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& outBytes)
{
	std::ifstream in(path, std::ios::binary | std::ios::ate);

	if (!in.is_open())
		return false;

	const std::streamoff length = in.tellg();

	if (length <= 0 || length > 2 * 1024 * 1024)
		return false;

	in.seekg(0, std::ios::beg);
	outBytes.resize(static_cast<size_t>(length));
	in.read(reinterpret_cast<char*>(outBytes.data()), length);
	return in.good();
}

bool ReadValidSnapshotFromDisk(int p1, int p2, int slot, uint32_t expectedStamp,
	SaveStateBlob::Snapshot& outSnapshot)
{
	std::vector<uint8_t> rawFile;
	if (!ReadFileBytes(SlotFilePath(p1, p2, slot), rawFile))
		return false;

	if (!SaveStateBlob::DeserializeFile(rawFile.data(), rawFile.size(), outSnapshot))
		return false;

	return outSnapshot.buildStamp == expectedStamp &&
		outSnapshot.p1Chara == p1 &&
		outSnapshot.p2Chara == p2 &&
		(outSnapshot.flags & SaveStateBlob::kFlagUnresolvedHeapPointer) == 0;
}

void QueueSaveJob(SaveJob&& job)
{
	{
		std::lock_guard<std::mutex> lock(g_ioMutex);
		bool replaced = false;
		for (SaveJob& existing : g_saveQueue)
		{
			if (existing.p1 == job.p1 && existing.p2 == job.p2 && existing.slot == job.slot)
			{
				existing.snapshot = std::move(job.snapshot);
				replaced = true;
				break;
			}
		}

		if (!replaced)
			g_saveQueue.push_back(std::move(job));
	}

	g_ioCv.notify_one();
}

void QueueScanJob(const ScanJob& job)
{
	{
		std::lock_guard<std::mutex> lock(g_ioMutex);
		g_pendingScan = job;
		g_hasPendingScan = true;
	}

	g_ioCv.notify_one();
}

void ProcessSaveJob(const SaveJob& job)
{
	std::vector<uint8_t> diskBytes;
	const bool ok = SaveStateBlob::SerializeFile(job.snapshot, diskBytes) &&
		WriteFileAtomic(SlotFilePath(job.p1, job.p2, job.slot), diskBytes);

	if (!ok)
	{
		LOG("TrainingSaveStates: async disk write failed for slot %d (p1=%d p2=%d)",
			job.slot + 1, job.p1, job.p2);
	}
}

void ProcessScanJob(const ScanJob& scan)
{
	SaveStateBlob::Snapshot snapshots[TrainingSaveStates::kSlotCount];
	bool valid[TrainingSaveStates::kSlotCount] = {};
	int firstSaved = -1;

	for (int i = 0; i < TrainingSaveStates::kSlotCount; ++i)
	{
		if (ReadValidSnapshotFromDisk(scan.p1, scan.p2, i, scan.buildStamp, snapshots[i]))
		{
			valid[i] = true;
			if (firstSaved < 0)
				firstSaved = i;
		}
	}

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		if (g_sessionId != scan.sessionId)
			return;

		for (int i = 0; i < TrainingSaveStates::kSlotCount; ++i)
		{
			if (!valid[i] || g_slots[i].hasSessionData)
				continue;

			g_slots[i].hasDiskFile = true;
			g_slots[i].hasDiskSnapshot = true;
			g_slots[i].diskSnapshot = std::move(snapshots[i]);
		}

		g_matchScanDone = true;
		UpdateSlotMaskLocked();

		if (!g_userTouchedSlot)
		{
			int initialSlot = -1;
			for (int i = 0; i < TrainingSaveStates::kSlotCount; ++i)
			{
				if (g_slots[i].hasSessionData || g_slots[i].hasDiskFile)
				{
					initialSlot = i;
					break;
				}
			}

			g_selectedSlot.store(initialSlot >= 0 ? initialSlot : 0);
			if (initialSlot >= 0)
				g_pendingAutoActivateSlot.store(initialSlot);
		}
	}
}

void IoWorkerLoop()
{
	for (;;)
	{
		SaveJob saveJob;
		bool hasSave = false;
		ScanJob scanJob;
		bool hasScan = false;

		{
			std::unique_lock<std::mutex> lock(g_ioMutex);
			g_ioCv.wait(lock, []() { return !g_saveQueue.empty() || g_hasPendingScan; });

			if (!g_saveQueue.empty())
			{
				saveJob = std::move(g_saveQueue.front());
				g_saveQueue.erase(g_saveQueue.begin());
				hasSave = true;
			}
			else if (g_hasPendingScan)
			{
				scanJob = g_pendingScan;
				g_hasPendingScan = false;
				hasScan = true;
			}
		}

		if (hasSave)
			ProcessSaveJob(saveJob);
		else if (hasScan)
			ProcessScanJob(scanJob);
	}
}

void EnsureIoWorkerStarted()
{
	std::lock_guard<std::mutex> lock(g_ioMutex);
	if (g_ioWorkerStarted)
		return;

	g_ioWorkerStarted = true;
	std::thread(IoWorkerLoop).detach();
}

uint32_t ReadPaniManagerLiveOwner(const void* mgr)
{
	if (mgr == nullptr)
		return 0;

	__try
	{
		const auto* const bytes = static_cast<const uint8_t*>(mgr);
		const uintptr_t begin = *reinterpret_cast<const uint32_t*>(bytes + 4);
		const uintptr_t end = *reinterpret_cast<const uint32_t*>(bytes + 8);
		if (begin < kMinHeapPointer || end <= begin)
			return 0;

		const uint32_t count = static_cast<uint32_t>((end - begin) >> 2);
		const uint32_t limit = count < 256u ? count : 256u;
		const uint32_t* const items = reinterpret_cast<const uint32_t*>(begin);

		for (uint32_t i = 0; i < limit; ++i)
		{
			const uint32_t anime = items[i];
			if (anime < kMinHeapPointer)
				continue;

			const uint32_t owner = *reinterpret_cast<const uint32_t*>(anime + 4);
			if (owner >= kMinHeapPointer)
				return owner;
		}
		return 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
}

bool IsNativeSave(const uint8_t* buffer)
{
	return buffer >= NativeSaveBuffer() && buffer < NativeSaveBuffer() + GameOffsets::kTrainingSaveStateBufferBytes;
}

void __fastcall HookedApplyDummySettings(int side, int keepSlot)
{
	g_applyDummySettingsHook.Original()(side, keepSlot);

	if (!g_nativeLoadRunning)
		return;

	g_nativeLoadRunning = false;

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		RecordingStates::Restore(g_nativeRecording);
	}

	CountDownLoadedState();
}

int __stdcall HookedDeserializeHudOverlay(uint8_t* buffer)
{
	if (IsNativeSave(buffer))
		g_nativeLoadRunning = true;

	if (buffer != nullptr)
	{
		const uintptr_t base = RvaToAddress(GameOffsets::kHudOverlaySlots);
		for (int i = 0; i < GameOffsets::kHudOverlaySlotCount; ++i)
		{
			const uint32_t off = 0x10u + static_cast<uint32_t>(i) * 4u;
			const uint32_t saved = SaveStateBlob::ReadBe32(buffer + off);
			if (saved == 0)
				continue;

			const uint32_t live = ReadDwordOrZero(base + static_cast<uintptr_t>(i) * 4u);
			if (live >= kMinHeapPointer && saved != live)
				SaveStateBlob::WriteBe32(buffer + off, live);
		}
	}

	return g_deserializeHudOverlayHook.Original()(buffer);
}

int __fastcall HookedDeserializePaniManager(void* manager, void* unused, uint8_t* buffer)
{
	const uint32_t prevOwner = t_activePaniOwner;
	const uint32_t liveOwner = ReadPaniManagerLiveOwner(manager);
	if (liveOwner >= kMinHeapPointer)
		t_activePaniOwner = liveOwner;

	const int ret = g_deserializePaniManagerHook.Original()(manager, unused, buffer);
	t_activePaniOwner = prevOwner;
	return ret;
}

int __fastcall HookedDeserializePaniAnime(void* anime, void* unused, uint8_t* buffer, uint8_t flag)
{
	uint32_t liveOwner = 0;
	if (anime != nullptr)
		TryReadDword(static_cast<const uint8_t*>(anime) + 4, liveOwner);

	if (liveOwner < kMinHeapPointer)
		liveOwner = t_activePaniOwner;

	const int ret = g_deserializePaniAnimeHook.Original()(anime, unused, buffer, flag);

	if (flag == 0 && anime != nullptr && liveOwner >= kMinHeapPointer)
	{
		uint32_t writtenOwner = 0;
		if (TryReadDword(static_cast<const uint8_t*>(anime) + 4, writtenOwner) &&
			writtenOwner != 0 && writtenOwner != liveOwner)
		{
			TryWriteDword(static_cast<uint8_t*>(anime) + 4, liveOwner);
		}
	}

	return ret;
}

bool LoadSlotBytes(int slot, std::vector<uint8_t>& outBytes, bool& outFromDisk)
{
	outFromDisk = false;
	int p1 = -1;
	int p2 = -1;
	uint64_t sessionId = 0;
	bool needFallbackRead = false;
	SaveStateBlob::Snapshot snapshot;
	bool hasSnapshot = false;

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		const SlotEntry& entry = g_slots[slot];

		if (entry.hasSessionData && entry.sessionId == g_sessionId && !entry.sessionData.empty())
		{
			outBytes = entry.sessionData;
			return true;
		}

		p1 = g_matchP1;
		p2 = g_matchP2;
		sessionId = g_sessionId;

		if (entry.hasDiskSnapshot)
		{
			snapshot = entry.diskSnapshot;
			hasSnapshot = true;
			outFromDisk = true;
		}
		else if (!g_matchScanDone && p1 >= 0 && p2 >= 0)
		{
			needFallbackRead = true;
			outFromDisk = true;
		}
		else
		{
			return false;
		}
	}

	if (needFallbackRead)
	{
		if (!ReadValidSnapshotFromDisk(p1, p2, slot, GetGameBuildStamp(), snapshot))
			return false;
		hasSnapshot = true;
	}

	if (!hasSnapshot)
		return false;

	SaveStateBlob::Anchors liveAnchors = {};
	if (!CaptureLiveAnchors(liveAnchors))
	{
		LOG("TrainingSaveStates: live anchors not ready for slot %d", slot + 1);
		return false;
	}

	if (!LiveHudOverlaySlotsReady())
	{
		LOG("TrainingSaveStates: live hud overlay slots not ready for slot %d", slot + 1);
		return false;
	}

	char error[160] = {};

	if (!SaveStateBlob::Relocate(snapshot, GetGameBaseAddress(), liveAnchors, kLiveBankResolver,
		outBytes, error, sizeof(error)))
	{
		LOG("TrainingSaveStates: slot %d relocation refused: %s", slot + 1, error);
		return false;
	}

	{
		std::lock_guard<std::mutex> lock(g_mutex);

		if (g_sessionId == sessionId && g_matchP1 == p1 && g_matchP2 == p2)
		{
			SlotEntry& entry = g_slots[slot];
			entry.hasDiskFile = true;
			entry.hasSessionData = true;
			entry.sessionId = g_sessionId;
			entry.sessionData = outBytes;
			UpdateSlotMaskLocked();
		}
	}

	return true;
}

bool ActivateSlotIntoNativeBuffer(int slot, bool clearValidOnMiss = true)
{
	if (slot < 0 || slot >= TrainingSaveStates::kSlotCount)
		return false;

	std::vector<uint8_t> prepared;
	bool fromDisk = false;

	if (!LoadSlotBytes(slot, prepared, fromDisk))
	{
		if (clearValidOnMiss)
			TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kTrainingSaveStateValid)), 0u);
		return false;
	}

	if (prepared.empty() || prepared.size() > GameOffsets::kTrainingSaveStateBufferBytes)
		return false;

	if (!TryWriteMemory(NativeSaveBuffer(), prepared.data(), prepared.size()))
		return false;

	if (!TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kTrainingSaveStateValid)), 1u))
		return false;

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_nativeRecording = g_slots[slot].recording;
	}

	if (fromDisk)
	{
		LOG("TrainingSaveStates: preloaded slot %d from disk (%u bytes)",
			slot + 1, static_cast<unsigned>(prepared.size()));
	}

	return true;
}

void StartNewMatchLocked(int p1, int p2, const SaveStateBlob::Anchors& anchors, ScanJob& outScan)
{
	g_matchP1 = p1;
	g_matchP2 = p2;
	g_matchAnchors = anchors;
	++g_sessionId;
	g_matchScanDone = false;
	g_userTouchedSlot = false;
	g_pendingAutoActivateSlot.store(-1);

	for (int i = 0; i < TrainingSaveStates::kSlotCount; ++i)
	{
		g_slots[i].hasDiskFile = false;
		g_slots[i].hasDiskSnapshot = false;
		g_slots[i].hasSessionData = false;
		g_slots[i].sessionId = 0;
		g_slots[i].diskSnapshot = {};
		g_slots[i].sessionData.clear();
		g_slots[i].recording = {};
	}

	g_selectedSlot.store(0);
	UpdateSlotMaskLocked();

	outScan.sessionId = g_sessionId;
	outScan.p1 = p1;
	outScan.p2 = p2;
	outScan.buildStamp = GetGameBuildStamp();
}

bool SyncMatchFast()
{
	const int p1 = GameState::GetLoadedCharacter(0);
	const int p2 = GameState::GetLoadedCharacter(1);

	if (p1 < 0 || p2 < 0)
		return false;

	ScanJob scanJob = {};
	bool shouldQueueScan = false;

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		if (QuickAnchorsMatchLocked(p1, p2))
			return true;

		SaveStateBlob::Anchors anchors = {};
		if (!CaptureLiveAnchors(anchors))
			return false;

		if (p1 != g_matchP1 || p2 != g_matchP2 || AnchorsChanged(anchors, g_matchAnchors))
		{
			StartNewMatchLocked(p1, p2, anchors, scanJob);
			shouldQueueScan = true;
		}
	}

	if (shouldQueueScan)
		QueueScanJob(scanJob);

	return true;
}

void RecordGamePointer(uint32_t blobOffset, uint32_t raw, SaveStateBlob::RelocKind kind, const char* context)
{
	if (raw == 0)
		return;

	if (raw >= g_capture.gameBase && raw < g_capture.gameEnd)
	{
		g_capture.relocations.push_back({ blobOffset,
			static_cast<uint32_t>(kind),
			static_cast<uint32_t>(raw - g_capture.gameBase), 0, 0 });
		return;
	}

	if (raw >= kMinHeapPointer)
	{
		++g_capture.unresolvedHeapPointers;
		LOG("TrainingSaveStates: unexpected %s pointer 0x%08x", context, raw);
	}
}

int __fastcall HookedSerializeActiveObjectTable(void* table, void* unused, uint8_t* buffer)
{
	const int written = g_serializeActiveObjectTableHook.Original()(table, unused, buffer);

	if (!g_capture.active || table == nullptr || buffer == nullptr || written < 8)
		return written;

	if (buffer < g_capture.base || buffer + written > g_capture.base + g_capture.maxBytes)
		return written;

	const uint32_t capacity = SaveStateBlob::ReadBe32(buffer);
	const uint32_t tableBaseOffset = static_cast<uint32_t>(buffer - g_capture.base);

	for (uint32_t i = 0; i < capacity; ++i)
	{
		const uint32_t relOffset = tableBaseOffset + 8u + i * 5u + 1u;

		if (static_cast<size_t>(relOffset) + 4u > g_capture.maxBytes)
			break;

		const uint32_t raw = SaveStateBlob::ReadBe32(g_capture.base + relOffset);
		RecordGamePointer(relOffset, raw, SaveStateBlob::RelocKind::GameRva, "active object table");
	}

	return written;
}

int __fastcall HookedSerializeChara(uint8_t* buffer, void* chara)
{
	if (g_capture.active)
	{
		g_capture.lastBattleObject = nullptr;
		g_capture.lastBattleObjectEnd = nullptr;
	}

	const int written = g_serializeCharaHook.Original()(buffer, chara);

	if (!g_capture.active || buffer == nullptr || chara == nullptr)
		return written;

	if (g_capture.lastBattleObject != chara || g_capture.lastBattleObjectEnd == nullptr)
		return written;

	const uint8_t* const slotsBuf = g_capture.lastBattleObjectEnd;
	const size_t slotsBytes = static_cast<size_t>(kCharaChildSlotCount) * sizeof(uint32_t);

	if (slotsBuf < g_capture.base || slotsBuf + slotsBytes > g_capture.base + g_capture.maxBytes)
		return written;

	const uint8_t* const charaBytes = static_cast<const uint8_t*>(chara);
	const uint32_t slotsBaseOffset = static_cast<uint32_t>(slotsBuf - g_capture.base);

	for (int i = 0; i < kCharaChildSlotCount; ++i)
	{
		const uint32_t blobOffset = slotsBaseOffset + static_cast<uint32_t>(i) * 4u;
		const uint32_t raw = SaveStateBlob::ReadBe32(g_capture.base + blobOffset);
		const uint32_t live = *reinterpret_cast<const uint32_t*>(charaBytes + kCharaChildSlotsOffset + static_cast<uintptr_t>(i) * 4u);

		if (raw != live)
		{
			++g_capture.unresolvedHeapPointers;
			LOG("TrainingSaveStates: chara child slot[%d] mismatch (buf 0x%08x vs obj 0x%08x)", i, raw, live);
			continue;
		}

		if (raw != 0 && IsAlignedSlotPointer(raw))
			RecordGamePointer(blobOffset, raw, SaveStateBlob::RelocKind::GameRva, "chara child slot");
	}

	return written;
}

int __fastcall HookedSerializeTrackedSlotData(void* slotData, void* unused, uint8_t* buffer)
{
	const int written = g_serializeTrackedSlotDataHook.Original()(slotData, unused, buffer);

	if (!g_capture.active || slotData == nullptr || buffer == nullptr || written < 0x30)
		return written;

	if (buffer < g_capture.base + kTrackedSlotHeaderBackOffset || buffer + 0x30 > g_capture.base + g_capture.maxBytes)
		return written;

	const uint32_t baseOffset = static_cast<uint32_t>(buffer - g_capture.base);
	const uint32_t headerPtr = SaveStateBlob::ReadBe32(buffer - kTrackedSlotHeaderBackOffset);

	if (headerPtr != 0 && IsAlignedSlotPointer(headerPtr))
		RecordGamePointer(baseOffset - kTrackedSlotHeaderBackOffset, headerPtr, SaveStateBlob::RelocKind::GameRva, "tracked slot header");

	const uint32_t ownerPtr = SaveStateBlob::ReadLe32(buffer);
	uint32_t liveOwner = 0;

	if (ownerPtr != 0 && TryReadDword(static_cast<const uint8_t*>(slotData) + kTrackedSlotOwnerOffset, liveOwner) &&
		ownerPtr == liveOwner && IsAlignedSlotPointer(ownerPtr))
	{
		RecordGamePointer(baseOffset, ownerPtr, SaveStateBlob::RelocKind::GameRvaLe, "tracked slot owner");
	}

	return written;
}

void TryCaptureChildPointerVector(const uint8_t* objBytes, uint8_t* buffer, int written, uint32_t objBlobBase)
{
	const uint32_t vecBegin = *reinterpret_cast<const uint32_t*>(objBytes + kObjChildVecBeginOffset);
	const uint32_t vecEnd = *reinterpret_cast<const uint32_t*>(objBytes + kObjChildVecEndOffset);

	if (vecBegin < kMinHeapPointer || vecEnd <= vecBegin)
		return;

	const uint32_t count = (vecEnd - vecBegin) >> 2;
	if (count == 0 || count > kMaxObjChildPointers)
		return;

	const int patternBytes = static_cast<int>(8u + count * 4u);
	if (written < patternBytes)
		return;

	std::vector<uint32_t> livePtrs(count);
	if (!TryReadMemory(livePtrs.data(), reinterpret_cast<const void*>(vecBegin), count * sizeof(uint32_t)))
		return;

	bool hasSlotPtr = false;
	for (uint32_t ptr : livePtrs)
	{
		if (ptr != 0 && IsAlignedSlotPointer(ptr))
		{
			hasSlotPtr = true;
			break;
		}
	}

	if (!hasSlotPtr)
		return;

	const uint32_t liveTag = *reinterpret_cast<const uint32_t*>(objBytes + kObjChildVecTagOffset);
	int matchedPos = -1;

	for (int pos = written - patternBytes; pos >= 0; --pos)
	{
		if (SaveStateBlob::ReadBe32(buffer + pos) != liveTag ||
			SaveStateBlob::ReadBe32(buffer + pos + 4) != count)
		{
			continue;
		}

		bool allMatch = true;
		for (uint32_t i = 0; i < count; ++i)
		{
			if (SaveStateBlob::ReadBe32(buffer + pos + 8 + static_cast<int>(i) * 4) != livePtrs[i])
			{
				allMatch = false;
				break;
			}
		}

		if (allMatch)
		{
			matchedPos = pos;
			break;
		}
	}

	if (matchedPos < 0)
	{
		++g_capture.unresolvedHeapPointers;
		LOG("TrainingSaveStates: could not locate child pointer vector (%u entries) in BattleObject", count);
		return;
	}

	for (uint32_t i = 0; i < count; ++i)
	{
		if (livePtrs[i] != 0 && IsAlignedSlotPointer(livePtrs[i]))
		{
			const uint32_t blobOffset = objBlobBase + static_cast<uint32_t>(matchedPos) + 8u + i * 4u;
			RecordGamePointer(blobOffset, livePtrs[i], SaveStateBlob::RelocKind::GameRva, "BattleObject child vector");
		}
	}
}

int __fastcall HookedSerializeEffectList(void* list, void* unused, uint8_t* buffer, uint8_t* seen)
{
	const int written = g_serializeEffectListHook.Original()(list, unused, buffer, seen);

	if (!g_capture.active || list == nullptr || buffer == nullptr)
		return written;

	if (buffer < g_capture.base || buffer >= g_capture.base + g_capture.maxBytes)
		return written;

	const int count = *reinterpret_cast<const int*>(list);

	if (count <= 0)
		return written;

	const uint32_t listBaseOffset = static_cast<uint32_t>(buffer - g_capture.base);

	for (int i = 0; i < count; ++i)
	{
		const uint32_t relOffset = listBaseOffset + 4u + static_cast<uint32_t>(i) * 4u;

		if (static_cast<size_t>(relOffset) + 4u > g_capture.maxBytes)
			break;

		const uint32_t raw = SaveStateBlob::ReadBe32(g_capture.base + relOffset);

		if (raw == 0)
			continue;

		if (raw >= g_capture.gameBase && raw < g_capture.gameEnd)
		{
			g_capture.relocations.push_back({ relOffset,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::GameRva),
				static_cast<uint32_t>(raw - g_capture.gameBase), 0, 0 });
		}
		else
		{
			++g_capture.unresolvedHeapPointers;
			LOG("TrainingSaveStates: unexpected effect list pointer 0x%08x", raw);
		}
	}

	return written;
}

int __fastcall HookedSerializeHitRecord(uint8_t* buffer, void* entry)
{
	const int written = g_serializeHitRecordHook.Original()(buffer, entry);

	if (!g_capture.active || buffer == nullptr || entry == nullptr)
		return written;

	if (buffer < g_capture.base || buffer + 8 > g_capture.base + g_capture.maxBytes)
		return written;

	const uint32_t blobBase = static_cast<uint32_t>(buffer - g_capture.base);
	const uint32_t* const fields = static_cast<const uint32_t*>(entry);
	const uint32_t attacker = fields[0];
	const uint32_t attackParam = fields[1];

	if (attacker != 0)
	{
		if (attacker >= g_capture.gameBase && attacker < g_capture.gameEnd)
		{
			g_capture.relocations.push_back({ blobBase,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::GameRva),
				static_cast<uint32_t>(attacker - g_capture.gameBase), 0, 0 });
		}
		else if (attacker >= kMinHeapPointer)
		{
			++g_capture.unresolvedHeapPointers;
			LOG("TrainingSaveStates: unexpected HitRecord attacker 0x%08x", attacker);
		}
	}

	if (attackParam >= kMinHeapPointer)
	{
		int preferredAnchor = -1;
		if (attacker >= g_capture.gameBase && attacker < g_capture.gameEnd)
		{
			const uint32_t attackerBank = ReadDwordOrZero(attacker + GameOffsets::kPlayerDataPaletteTable);
			preferredAnchor = FindAnchorIndex(g_capture.anchors, attackerBank);
		}

		uint32_t patIndex = 0;
		uint32_t frameIndex = 0;
		int matchedAnchor = -1;

		if (preferredAnchor >= 0 && preferredAnchor < kHa6BankAnchorCount &&
			ScanFrameExtraInBank(g_capture.anchors.ptrs[preferredAnchor], attackParam, patIndex, frameIndex))
		{
			matchedAnchor = preferredAnchor;
		}
		else
		{
			for (int anchor = 0; anchor < kHa6BankAnchorCount; ++anchor)
			{
				if (anchor == preferredAnchor)
					continue;

				if (ScanFrameExtraInBank(g_capture.anchors.ptrs[anchor], attackParam, patIndex, frameIndex))
				{
					matchedAnchor = anchor;
					break;
				}
			}
		}

		if (matchedAnchor >= 0)
		{
			g_capture.relocations.push_back({ blobBase + 4u,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::FrameExtraPtr),
				static_cast<uint32_t>(matchedAnchor), patIndex, frameIndex });
		}
		else
		{
			++g_capture.unresolvedHeapPointers;
			LOG("TrainingSaveStates: unanchored HitRecord attack pointer 0x%08x (attacker 0x%08x)",
				attackParam, attacker);
		}
	}

	return written;
}

bool TryCaptureHa6Pointers(const uint8_t* objBytes, uint32_t objBlobBase, int bankAnchor)
{
	const uint32_t rawPat = SaveStateBlob::ReadBe32(g_capture.base + objBlobBase + kBufOffPattern);
	const uint32_t rawFrame = SaveStateBlob::ReadBe32(g_capture.base + objBlobBase + kBufOffFrame);
	const uint32_t rawExtra = SaveStateBlob::ReadBe32(g_capture.base + objBlobBase + kBufOffFrameExtra);

	const uint32_t livePat = *reinterpret_cast<const uint32_t*>(objBytes + 0x650);
	const uint32_t liveFrame = *reinterpret_cast<const uint32_t*>(objBytes + GameOffsets::kCharaFrameObject);
	const uint32_t liveExtra = *reinterpret_cast<const uint32_t*>(objBytes + 0x658);

	if (rawPat != livePat || rawFrame != liveFrame || rawExtra != liveExtra)
		return false;

	if (rawPat == 0 && rawFrame == 0 && rawExtra == 0)
		return true;

	const uint32_t hintPattern = *reinterpret_cast<const uint32_t*>(objBytes + GameOffsets::kPlayerDataPattern);
	const uint32_t hintFrame = *reinterpret_cast<const uint32_t*>(objBytes + GameOffsets::kPlayerDataFrameIndex);

	const auto resolveWithAnchor = [&](int anchor) -> bool
	{
		if (anchor < 0 || anchor >= kHa6BankAnchorCount)
			return false;

		const uint32_t bankPtr = g_capture.anchors.ptrs[anchor];
		if (bankPtr < kMinHeapPointer)
			return false;

		uint32_t patIndex = hintPattern;
		uint32_t framePatIndex = hintPattern;
		uint32_t frameIndex = hintFrame;
		bool patOk = rawPat == 0;
		bool frameOk = rawFrame == 0;
		bool extraOk = rawExtra == 0;

		if (!patOk && FindPatternInBank(bankPtr, rawPat, hintPattern, patIndex))
			patOk = true;

		if (!frameOk && FindFrameInBank(bankPtr, rawFrame, patIndex, hintFrame, framePatIndex, frameIndex))
			frameOk = true;

		if (!extraOk && frameOk && ResolveHa6FrameExtra(bankPtr, framePatIndex, frameIndex) == rawExtra)
			extraOk = true;

		if (!patOk || !frameOk || !extraOk)
			return false;

		if (rawPat != 0)
		{
			g_capture.relocations.push_back({ objBlobBase + kBufOffPattern,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::PatternPtr),
				static_cast<uint32_t>(anchor), patIndex, 0 });
		}

		if (rawFrame != 0)
		{
			g_capture.relocations.push_back({ objBlobBase + kBufOffFrame,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::FramePtr),
				static_cast<uint32_t>(anchor), framePatIndex, frameIndex });
		}

		if (rawExtra != 0)
		{
			g_capture.relocations.push_back({ objBlobBase + kBufOffFrameExtra,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::FrameExtraPtr),
				static_cast<uint32_t>(anchor), framePatIndex, frameIndex });
		}

		return true;
	};

	if (resolveWithAnchor(bankAnchor))
		return true;

	for (int anchor = 0; anchor < kHa6BankAnchorCount; ++anchor)
	{
		if (anchor != bankAnchor && resolveWithAnchor(anchor))
			return true;
	}

	return false;
}

void TryCaptureSubObjAsset(const uint8_t* objBytes, uint8_t* buffer, int written, uint32_t objBlobBase)
{
	const uint32_t liveAsset = *reinterpret_cast<const uint32_t*>(objBytes + GameOffsets::kPlayerDataSubObjAsset);
	if (liveAsset < kMinHeapPointer)
		return;

	if (written < static_cast<int>(kSubObjSerializedBytes))
	{
		++g_capture.unresolvedHeapPointers;
		return;
	}

	const uint32_t livePat = *reinterpret_cast<const uint32_t*>(objBytes + GameOffsets::kPlayerDataPattern);
	const uint32_t liveFrame = *reinterpret_cast<const uint32_t*>(objBytes + GameOffsets::kPlayerDataFrameIndex);
	const uint8_t liveFlag = objBytes[GameOffsets::kPlayerDataSubObjFlag] != 0 ? 1u : 0u;
	const uint32_t livePrev = *reinterpret_cast<const uint32_t*>(objBytes + GameOffsets::kPlayerDataSubObjPrev);

	int matchedPos = -1;
	const int startPos = written - 4;
	const int minPos = static_cast<int>(kSubObjAssetBufOffset);

	for (int pos = startPos; pos >= minPos; --pos)
	{
		if (SaveStateBlob::ReadBe32(buffer + pos) != liveAsset)
			continue;

		if (SaveStateBlob::ReadBe32(buffer + pos - 4) != livePrev)
			continue;

		if (buffer[pos - 5] != liveFlag)
			continue;

		if (SaveStateBlob::ReadBe32(buffer + pos - kSubObjAssetBufOffset) != livePat ||
			SaveStateBlob::ReadBe32(buffer + pos - kSubObjAssetBufOffset + 4) != liveFrame)
		{
			continue;
		}

		matchedPos = pos;
		break;
	}

	if (matchedPos < 0)
	{
		++g_capture.unresolvedHeapPointers;
		LOG("TrainingSaveStates: could not locate subobj asset 0x%08x in BattleObject", liveAsset);
		return;
	}

	const uint32_t blobOffset = objBlobBase + static_cast<uint32_t>(matchedPos);

	if (liveAsset >= g_capture.gameBase && liveAsset < g_capture.gameEnd)
	{
		g_capture.relocations.push_back({ blobOffset,
			static_cast<uint32_t>(SaveStateBlob::RelocKind::GameRva),
			static_cast<uint32_t>(liveAsset - g_capture.gameBase), 0, 0 });
		return;
	}

	const int anchorIndex = FindAnchorIndex(g_capture.anchors, liveAsset);
	if (anchorIndex >= 0)
	{
		g_capture.relocations.push_back({ blobOffset,
			static_cast<uint32_t>(SaveStateBlob::RelocKind::AssetAnchor),
			static_cast<uint32_t>(anchorIndex), 0, 0 });
		return;
	}

	if (IsReadableMemory(reinterpret_cast<void*>(liveAsset), sizeof(uint32_t)))
	{
		++g_capture.unresolvedHeapPointers;
		LOG("TrainingSaveStates: unanchored subobj asset pointer 0x%08x", liveAsset);
	}
}

int __fastcall HookedSerializeBattleObject(uint8_t* buffer, void* object)
{
	const int written = g_serializeObjectHook.Original()(buffer, object);

	if (!g_capture.active || buffer == nullptr || object == nullptr)
		return written;

	if (buffer < g_capture.base || buffer >= g_capture.base + g_capture.maxBytes)
		return written;

	const uint32_t objBlobBase = static_cast<uint32_t>(buffer - g_capture.base);
	const uint8_t* const objBytes = static_cast<const uint8_t*>(object);

	for (const FieldBinding& field : kSlotPointerFields)
	{
		const uint32_t blobOffset = objBlobBase + field.bufferOffset;

		if (static_cast<size_t>(blobOffset) + 4u > g_capture.maxBytes)
			continue;

		const uint32_t raw = SaveStateBlob::ReadBe32(g_capture.base + blobOffset);
		const uint32_t live = *reinterpret_cast<const uint32_t*>(objBytes + field.objectOffset);

		if (raw != live)
		{
			++g_capture.unresolvedHeapPointers;
			LOG("TrainingSaveStates: field +0x%x mismatch (buf 0x%08x vs obj 0x%08x)",
				static_cast<unsigned>(field.objectOffset), raw, live);
			continue;
		}

		if (raw != 0 && IsAlignedSlotPointer(raw))
		{
			g_capture.relocations.push_back({ blobOffset,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::GameRva),
				static_cast<uint32_t>(raw - g_capture.gameBase), 0, 0 });
		}
	}

	int bankAnchor = -1;

	for (const FieldBinding& field : kDirectAssetFields)
	{
		const uint32_t blobOffset = objBlobBase + field.bufferOffset;

		if (static_cast<size_t>(blobOffset) + 4u > g_capture.maxBytes)
			continue;

		const uint32_t raw = SaveStateBlob::ReadBe32(g_capture.base + blobOffset);
		const uint32_t live = *reinterpret_cast<const uint32_t*>(objBytes + field.objectOffset);

		if (raw != live)
		{
			++g_capture.unresolvedHeapPointers;
			LOG("TrainingSaveStates: asset +0x%x mismatch (buf 0x%08x vs obj 0x%08x)",
				static_cast<unsigned>(field.objectOffset), raw, live);
			continue;
		}

		if (raw == 0)
			continue;

		if (raw >= g_capture.gameBase && raw < g_capture.gameEnd)
		{
			g_capture.relocations.push_back({ blobOffset,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::GameRva),
				static_cast<uint32_t>(raw - g_capture.gameBase), 0, 0 });
			continue;
		}

		const int anchorIndex = FindAnchorIndex(g_capture.anchors, raw);

		if (anchorIndex >= 0)
		{
			if (field.objectOffset == GameOffsets::kPlayerDataPaletteTable)
				bankAnchor = anchorIndex;

			g_capture.relocations.push_back({ blobOffset,
				static_cast<uint32_t>(SaveStateBlob::RelocKind::AssetAnchor),
				static_cast<uint32_t>(anchorIndex), 0, 0 });
			continue;
		}

		if (raw >= kMinHeapPointer && IsReadableMemory(reinterpret_cast<void*>(raw), sizeof(uint32_t)))
		{
			++g_capture.unresolvedHeapPointers;
			LOG("TrainingSaveStates: unanchored heap pointer at obj 0x%p +0x%x = 0x%08x",
				object, static_cast<unsigned>(field.objectOffset), raw);
		}
	}

	if (static_cast<size_t>(objBlobBase) + kBufOffFrameExtra + 4u <= g_capture.maxBytes &&
		!TryCaptureHa6Pointers(objBytes, objBlobBase, bankAnchor))
	{
		++g_capture.unresolvedHeapPointers;
		LOG("TrainingSaveStates: unanchored ha6 pointers at obj 0x%p (+650=0x%08x +654=0x%08x +658=0x%08x bank=%d)",
			object,
			SaveStateBlob::ReadBe32(g_capture.base + objBlobBase + kBufOffPattern),
			SaveStateBlob::ReadBe32(g_capture.base + objBlobBase + kBufOffFrame),
			SaveStateBlob::ReadBe32(g_capture.base + objBlobBase + kBufOffFrameExtra),
			bankAnchor);
	}

	TryCaptureSubObjAsset(objBytes, buffer, written, objBlobBase);
	TryCaptureChildPointerVector(objBytes, buffer, written, objBlobBase);

	g_capture.lastBattleObject = object;
	g_capture.lastBattleObjectEnd = written > 0 ? buffer + written : nullptr;

	return written;
}

int __stdcall HookedSerializeBattleState(int mode, uint8_t* buffer, int unused)
{
	const bool shouldCapture = mode == 0 && buffer == NativeSaveBuffer() &&
		IsTrainingSaveActiveFlagSet() && TrainingSaveStates::IsAvailable();

	if (!shouldCapture)
		return g_serializeStateHook.Original()(mode, buffer, unused);

	int targetSlot = g_selectedSlot.load();
	if (targetSlot < 0 || targetSlot >= TrainingSaveStates::kSlotCount)
		targetSlot = 0;

	g_capture.active = true;
	g_capture.base = buffer;
	g_capture.maxBytes = GameOffsets::kTrainingSaveStateBufferBytes;
	g_capture.gameBase = GetGameBaseAddress();
	g_capture.gameEnd = g_capture.gameBase + GetGameModuleSize();
	g_capture.charaBase = RvaToAddress(GameOffsets::kCharaArrayBase);
	g_capture.effectBase = RvaToAddress(GameOffsets::kEffectArrayBase);
	g_capture.commonObj = RvaToAddress(GameOffsets::kCommonBattleObject);
	g_capture.relocations.clear();
	g_capture.unresolvedHeapPointers = 0;
	g_capture.lastBattleObject = nullptr;
	g_capture.lastBattleObjectEnd = nullptr;
	CaptureLiveAnchors(g_capture.anchors);

	const RecordingState recording = RecordingStates::Capture();
	const int written = g_serializeStateHook.Original()(mode, buffer, unused);

	g_capture.active = false;

	if (written <= 0 || static_cast<size_t>(written) > GameOffsets::kTrainingSaveStateBufferBytes)
		return written;

	const int p1 = GameState::GetLoadedCharacter(0);
	const int p2 = GameState::GetLoadedCharacter(1);

	if (p1 < 0 || p2 < 0)
		return written;

	SaveStateBlob::Snapshot snapshot;
	snapshot.buildStamp = GetGameBuildStamp();
	snapshot.p1Chara = p1;
	snapshot.p2Chara = p2;
	snapshot.flags = g_capture.unresolvedHeapPointers > 0 ? SaveStateBlob::kFlagUnresolvedHeapPointer : 0u;
	snapshot.data.assign(buffer, buffer + written);
	snapshot.relocations = g_capture.relocations;

	const bool willPersist = snapshot.flags == 0;
	const size_t relocCount = snapshot.relocations.size();
	ScanJob pendingScan = {};
	bool needScan = false;

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		if (p1 != g_matchP1 || p2 != g_matchP2 || AnchorsChanged(g_capture.anchors, g_matchAnchors))
		{
			StartNewMatchLocked(p1, p2, g_capture.anchors, pendingScan);
			needScan = true;
		}

		g_userTouchedSlot = true;
		g_pendingAutoActivateSlot.store(-1);

		SlotEntry& slot = g_slots[targetSlot];
		slot.hasSessionData = true;
		slot.sessionId = g_sessionId;
		slot.sessionData = snapshot.data;
		slot.recording = recording;
		g_nativeRecording = recording;
		slot.hasDiskFile = willPersist;
		slot.hasDiskSnapshot = false;
		slot.diskSnapshot = {};
		UpdateSlotMaskLocked();
	}

	g_selectedSlot.store(targetSlot);

	if (willPersist)
	{
		SaveJob job;
		job.p1 = p1;
		job.p2 = p2;
		job.slot = targetSlot;
		job.snapshot = std::move(snapshot);
		QueueSaveJob(std::move(job));
	}

	if (needScan)
		QueueScanJob(pendingScan);

	LOG("TrainingSaveStates: saved slot %d (p1=%d p2=%d bytes=%d relocs=%u unresolved=%d disk=%s)",
		targetSlot + 1, p1, p2, written, static_cast<unsigned>(relocCount),
		g_capture.unresolvedHeapPointers, willPersist ? "queued" : "session-only");

	return written;
}

template <typename... Hooks>
void SetHooksEnabled(bool enabled, const Hooks&... hooks)
{
	(hooks.SetEnabled(enabled), ...);
}

// While an online training battle reloads there is no session for a moment, so OnlineState alone reads as offline.
bool IsOnlineBattle()
{
	return OnlineState::IsOnline() || OnlineTrainingBattle::IsActive();
}

void ParkHooksOutsideTraining()
{
	const bool wanted = GameState::IsTrainingBattle() && !IsOnlineBattle();

	if (wanted == g_hooksEnabled)
		return;

	g_hooksEnabled = wanted;
	SetHooksEnabled(wanted, g_serializeActiveObjectTableHook, g_serializeCharaHook, g_serializeEffectListHook,
		g_serializeHitRecordHook, g_serializeObjectHook, g_serializeTrackedSlotDataHook, g_serializeStateHook,
		g_deserializeHudOverlayHook, g_deserializePaniManagerHook, g_deserializePaniAnimeHook,
		g_applyDummySettingsHook);

	LOG("TrainingSaveStates: hooks %s", wanted ? "back on" : "parked outside training");
}

}

bool TrainingSaveStates::Install()
{
	if (g_installed)
		return true;

	if (!MemoryMap::IsSupportedVersion())
	{
		LOG("TrainingSaveStates: disabled on unmeasured game build");
		return false;
	}

	const bool hooked =
		g_serializeActiveObjectTableHook.InstallRva(GameOffsets::kFnSerializeActiveObjectTable, &HookedSerializeActiveObjectTable) &&
		g_serializeCharaHook.InstallRva(GameOffsets::kFnSerializeChara, &HookedSerializeChara) &&
		g_serializeEffectListHook.InstallRva(GameOffsets::kFnSerializeEffectList, &HookedSerializeEffectList) &&
		g_serializeHitRecordHook.InstallRva(GameOffsets::kFnSerializeHitRecord, &HookedSerializeHitRecord) &&
		g_serializeObjectHook.InstallRva(GameOffsets::kFnSerializeBattleObject, &HookedSerializeBattleObject) &&
		g_serializeTrackedSlotDataHook.InstallRva(GameOffsets::kFnSerializeTrackedSlotData, &HookedSerializeTrackedSlotData) &&
		g_serializeStateHook.InstallRva(GameOffsets::kFnSerializeBattleState, &HookedSerializeBattleState) &&
		g_deserializeHudOverlayHook.InstallRva(GameOffsets::kFnDeserializeHudOverlay, &HookedDeserializeHudOverlay) &&
		g_deserializePaniManagerHook.InstallRva(GameOffsets::kFnDeserializePaniManager, &HookedDeserializePaniManager) &&
		g_deserializePaniAnimeHook.InstallRva(GameOffsets::kFnDeserializePaniAnime, &HookedDeserializePaniAnime);

	if (!hooked)
	{
		LOG("TrainingSaveStates: failed to install save-state hooks");
		return false;
	}

	g_applyDummySettingsHook.InstallRva(GameOffsets::kFnApplyDummySettings, &HookedApplyDummySettings);

	EnsureIoWorkerStarted();
	g_installed = true;
	LOG("TrainingSaveStates: hooks installed");
	return true;
}

bool TrainingSaveStates::IsAvailable()
{
	if (!g_installed || !MemoryMap::IsSupportedVersion())
		return false;

	if (IsOnlineBattle() || !GameState::IsTrainingBattle() || IsStandbyActive())
		return false;

	return GameState::GetLoadedCharacter(0) >= 0 && GameState::GetLoadedCharacter(1) >= 0;
}

void TrainingSaveStates::OnFrame()
{
	if (g_installed)
		ParkHooksOutsideTraining();

	if (!IsAvailable())
	{
		g_loadCountdown.Forget();
		return;
	}

	SyncMatchFast();

	const int autoSlot = g_pendingAutoActivateSlot.exchange(-1);
	if (autoSlot >= 0)
		ActivateSlotIntoNativeBuffer(autoSlot);
}

void TrainingSaveStates::SyncMatch()
{
	if (!IsAvailable())
		return;

	SyncMatchFast();
}

bool TrainingSaveStates::HasSlot(int slot)
{
	if (slot < 0 || slot >= kSlotCount)
		return false;

	return (g_slotPresentMask.load(std::memory_order_acquire) & (1u << slot)) != 0;
}

int TrainingSaveStates::SelectedSlot()
{
	return g_selectedSlot.load();
}

bool TrainingSaveStates::SelectSlot(int slot)
{
	if (slot < 0 || slot >= kSlotCount || !IsAvailable())
		return false;

	SyncMatchFast();

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_userTouchedSlot = true;
		g_pendingAutoActivateSlot.store(-1);
	}

	g_selectedSlot.store(slot);
	ActivateSlotIntoNativeBuffer(slot);
	return true;
}

bool TrainingSaveStates::RequestSave()
{
	if (!IsAvailable())
		return false;

	SyncMatchFast();
	return TrainingMenu::CloseWithAction(GameOffsets::kTrainingMenuActionSaveState);
}

bool TrainingSaveStates::RequestLoad()
{
	if (!IsAvailable())
		return false;

	SyncMatchFast();
	const int slot = g_selectedSlot.load();

	if (!ActivateSlotIntoNativeBuffer(slot))
		return false;

	return TrainingMenu::CloseWithAction(GameOffsets::kTrainingMenuActionLoadState);
}

bool TrainingSaveStates::SaveSlotDirect(int slot)
{
	if (slot < 0 || slot >= kSlotCount || !IsAvailable())
		return false;

	SyncMatchFast();

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_userTouchedSlot = true;
		g_pendingAutoActivateSlot.store(-1);
	}

	g_selectedSlot.store(slot);

	if (TrainingMenu::IsActive())
		return TrainingMenu::CloseWithAction(GameOffsets::kTrainingMenuActionSaveState);

	return TriggerNativeCommand(kNativeSaveCommand);
}

bool TrainingSaveStates::LoadSlotDirect(int slot)
{
	if (slot < 0 || slot >= kSlotCount || !IsAvailable())
		return false;

	SyncMatchFast();

	if (!ActivateSlotIntoNativeBuffer(slot, false))
		return false;

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_userTouchedSlot = true;
		g_pendingAutoActivateSlot.store(-1);
	}

	g_selectedSlot.store(slot);

	if (TrainingMenu::IsActive())
		return TrainingMenu::CloseWithAction(GameOffsets::kTrainingMenuActionLoadState);

	return TriggerNativeCommand(kNativeLoadCommand);
}
