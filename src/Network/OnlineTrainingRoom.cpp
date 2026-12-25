#include "Network/OnlineTrainingRoom.h"

#include "Core/Config/Features.h"
#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameDraw.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Lobby/RoomSeat.h"
#include "Hooks/GameHook.h"
#include "Network/ModPresence.h"
#include "Network/NetLog.h"
#include "Network/OnlineTrainingProtocol.h"
#include "Network/Steam/SteamInterfaces.h"

#include <Windows.h>

#include <atomic>
#include <cstring>

namespace {

using AddRowFn = void(__thiscall*)(void* self, const char* label, const char* const* choices,
	const uint32_t* icons, int count, int defVal, int rowId, uint32_t isAction, uint32_t arg8);
using RoomApplyRawFn = void(*)();
using RoomApplyCallFn = void(__fastcall*)(void* self, void* edx);
using CreateRoomCommitFn = void(__thiscall*)(void* self, uint32_t a1);
using ChangeRoomCommitFn = void(__fastcall*)(void* self, void* edx);
using LobbySlotDrawFn = void(__fastcall*)(void* self, void* edx, const int* slotInfo, uintptr_t arg2);
using RoomSearchRowDrawFn = void(__fastcall*)(void* self, void* edx, int visualIdx, int dataIdx, const void* row);
using RoomPolicyDrawRawFn = void(*)();

constexpr const char* kChoiceLabel = "Online Training";
constexpr const char* kSearchBadgeText = "TRAINING ROOM";
constexpr const char* kBannerReadyText = "ONLINE TRAINING ROOM";
constexpr const char* kBannerNoModText = "ONLINE TRAINING - MOD REQUIRED";
constexpr const char* kSeatReadyText = "TRAINING";
constexpr const char* kSeatNoModText = "MOD REQUIRED";
constexpr const char* kRowReadyText = "TRN";
constexpr const char* kRowNoModText = "NO MOD";

constexpr int kVanillaPracticeChoice = 2;
constexpr int kMaxSearchLobbies = 64;
constexpr int kMaxVisibleSearchRows = 6;
constexpr DWORD kSearchScanIntervalMs = 500;
constexpr DWORD kLobbyPollIntervalMs = 250;

constexpr uintptr_t kChangeRoomPolicyType0Offset = 0x508;
constexpr uintptr_t kChangeRoomPolicyType1Offset = 0x2d8;
constexpr uintptr_t kChangeRoomPolicyAltOffset = 0x498;
constexpr uintptr_t kCreateRoomApplyPolicyOffset = 0x634;
constexpr uintptr_t kChangeRoomApplyPolicyOffset = 0x2d8;
constexpr uintptr_t kCreateRoomRowIdOffset = 0x44;
constexpr int kCreateRoomPolicyRowType0 = 10;
constexpr int kCreateRoomPolicyRowType1 = 6;

constexpr int kRoomPolicyPracticeTableIndex = 4;

constexpr int kLobbyRowBaseIndex = 2;
constexpr int kLobbyRowHeight = 60;
constexpr int kLobbyRowBadgeRightX = 296;
constexpr int kLobbyFighterX[2] = { 835, 1082 };
constexpr int kLobbyFighterY = 322;
constexpr int kLobbyPanelHiddenSlideX = -350;
constexpr int kLobbyBannerLayer = 0x235;
constexpr int kSearchRightX = 762;
constexpr int kSearchRowHeight = 100;
constexpr int kSearchBadgeLayer = 0x6A;

constexpr int kSmallFont = 0;
constexpr int kFallbackScale = 80;
constexpr int kBannerFont = 1;
constexpr uint32_t kTrainingColour = 0xFF4CE8FF;
constexpr uint32_t kWarningColour = 0xFFFF7A66;
constexpr uint32_t kShadowColour = 0xC0000000;
constexpr uint32_t kBannerBgColour = 0xC80E1622;

GameHook<AddRowFn> g_createAddRowHook("CreateRoomAddRow");
GameHook<AddRowFn> g_changeAddRowHook("ChangeRoomAddRow");
GameHook<RoomApplyRawFn> g_createApplyHook("CreateRoomApply");
GameHook<RoomApplyRawFn> g_changeApplyHook("ChangeRoomApply");
GameHook<CreateRoomCommitFn> g_createCommitHook("CreateRoomCommit");
GameHook<ChangeRoomCommitFn> g_changeCommitHook("ChangeRoomCommit");
GameHook<LobbySlotDrawFn> g_lobbySlotDrawHook("LobbySlotDraw");
GameHook<RoomSearchRowDrawFn> g_searchRowDrawHook("RoomSearchRowDraw");
GameHook<RoomPolicyDrawRawFn> g_roomPolicyDrawHook("RoomPolicyDraw");

std::atomic<bool> g_roomIsTraining{ false };
std::atomic<bool> g_lastCreatedTraining{ false };
std::atomic<bool> g_trainingChoiceShown{ false };
std::atomic<bool> g_pendingCreateTraining{ false };
std::atomic<int> g_pendingPublishMode{ -1 };
std::atomic<uint64_t> g_activeLobby{ 0 };
std::atomic<uint64_t> g_localSteamId{ 0 };
std::atomic<uint64_t> g_lobbyOwnerId{ 0 };

SRWLOCK g_searchLock = SRWLOCK_INIT;
uint64_t g_searchOwners[kMaxSearchLobbies] = {};
int g_searchOwnerCount = 0;

DWORD g_lastSearchScanMs = 0;
DWORD g_lastLobbyPollMs = 0;
uint64_t g_workerLastLobby = 0;
int g_lastBannerSlot = -1;

bool ShouldHideUi()
{
	return g_modVals.streamerMode || Features::IsStreamerModeFrozen();
}

// The current font changes between room screens and turns blurry when scaled, so the text asks for a font whose
// own size already fits.
GameDraw::Style NativeSize(int font)
{
	const GameDraw::Style wanted = { font, GameOffsets::kFontFullScale };
	return GameDraw::LineHeight(wanted) > 0 ? wanted : GameDraw::Style{ GameDraw::kCurrentFont, kFallbackScale };
}

void DrawOutlined(GameDraw::Align align, int x, int y, const char* text, uint32_t colour, int layer, int font)
{
	const GameDraw::Style style = NativeSize(font);
	GameDraw::Text(align, x + 1, y + 1, text, kShadowColour, layer - 1, style);
	GameDraw::Text(align, x, y, text, colour, layer, style);
}

int* FindCreateRoomPolicyValuePtr(void* self)
{
	if (self == nullptr)
		return nullptr;

	auto* const root = static_cast<uint8_t*>(self);
	uint8_t useAlt = 0;
	uint32_t roomType = 0;
	if (!TryReadMemory(&useAlt, root + GameOffsets::kPlayerMatchUseAltSettings, sizeof(useAlt)) ||
		!TryReadDword(root + GameOffsets::kPlayerMatchRoomType, roomType))
	{
		return nullptr;
	}

	const uintptr_t menuOffset = useAlt != 0
		? GameOffsets::kPlayerMatchAltSettings
		: GameOffsets::kPlayerMatchSettings;
	const uint8_t* const menu = root + menuOffset;

	uint32_t pagesBegin = 0;
	uint32_t pagesEnd = 0;
	if (!TryReadDword(menu + GameOffsets::kMenuPages, pagesBegin) ||
		!TryReadDword(menu + GameOffsets::kMenuPages + sizeof(uint32_t), pagesEnd) ||
		pagesBegin == 0 || pagesEnd - pagesBegin < GameOffsets::kMenuPageStride)
	{
		return nullptr;
	}

	uint32_t rowsBegin = 0;
	uint32_t rowsEnd = 0;
	if (!TryReadDword(reinterpret_cast<const void*>(static_cast<uintptr_t>(pagesBegin)), rowsBegin) ||
		!TryReadDword(reinterpret_cast<const void*>(static_cast<uintptr_t>(pagesBegin + sizeof(uint32_t))), rowsEnd) ||
		rowsBegin == 0 || rowsEnd <= rowsBegin)
	{
		return nullptr;
	}

	const int count = static_cast<int>((rowsEnd - rowsBegin) / GameOffsets::kMenuRowStride);
	auto* const base = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(rowsBegin));

	for (int i = 0; i < count; ++i)
	{
		uint32_t rowId = 0;
		if (TryReadDword(base + i * GameOffsets::kMenuRowStride + kCreateRoomRowIdOffset, rowId) &&
			rowId == static_cast<uint32_t>(OnlineTrainingProtocol::kRoomPolicyRowId))
		{
			return reinterpret_cast<int*>(base + i * GameOffsets::kMenuRowStride + GameOffsets::kMenuRowValue);
		}
	}

	const int fallbackRow = (useAlt != 0 || roomType == 0) ? kCreateRoomPolicyRowType0 : kCreateRoomPolicyRowType1;
	if (fallbackRow >= 0 && fallbackRow < count)
		return reinterpret_cast<int*>(base + fallbackRow * GameOffsets::kMenuRowStride + GameOffsets::kMenuRowValue);

	return nullptr;
}

int* FindChangeRoomPolicyValuePtr(void* self)
{
	if (self == nullptr)
		return nullptr;

	auto* const base = static_cast<uint8_t*>(self);
	uint8_t useAlt = 0;
	uint32_t roomType = 0;
	if (!TryReadMemory(&useAlt, base + 0x3cc, sizeof(useAlt)) ||
		!TryReadDword(base + 0x18, roomType))
	{
		return nullptr;
	}

	const uintptr_t vecPtrOff = useAlt != 0 ? 0xd0 : 0x30;
	uint32_t pageVec = 0;
	uint32_t rowsBase = 0;
	if (!TryReadDword(base + vecPtrOff, pageVec) || pageVec == 0 ||
		!TryReadDword(reinterpret_cast<const void*>(static_cast<uintptr_t>(pageVec)), rowsBase) || rowsBase == 0)
	{
		return nullptr;
	}

	uintptr_t fieldOffset = 0;
	if (useAlt != 0)
		fieldOffset = kChangeRoomPolicyAltOffset;
	else if (roomType == 0)
		fieldOffset = kChangeRoomPolicyType0Offset;
	else if (roomType == 1)
		fieldOffset = kChangeRoomPolicyType1Offset;
	else
		return nullptr;

	return reinterpret_cast<int*>(static_cast<uintptr_t>(rowsBase) + fieldOffset);
}

void ForwardAddRow(AddRowFn original, void* self, const char* label, const char* const* choices,
	const uint32_t* icons, int count, int defVal, int rowId, uint32_t isAction, uint32_t arg8, bool preferTraining)
{
	if (rowId == OnlineTrainingProtocol::kRoomPolicyRowId)
		g_trainingChoiceShown.store(!ShouldHideUi() && count == 3 && choices != nullptr);

	if (rowId != OnlineTrainingProtocol::kRoomPolicyRowId || !g_trainingChoiceShown.load())
	{
		original(self, label, choices, icons, count, defVal, rowId, isAction, arg8);
		return;
	}

	const char* extendedChoices[4] = { choices[0], choices[1], choices[2], kChoiceLabel };
	uint32_t extendedIcons[4] = {};
	const uint32_t* iconArg = icons;
	if (icons != nullptr)
	{
		extendedIcons[0] = icons[0];
		extendedIcons[1] = icons[1];
		extendedIcons[2] = icons[2];
		extendedIcons[3] = icons[2];
		iconArg = extendedIcons;
	}

	const int selectedDefault = preferTraining ? OnlineTrainingProtocol::kRoomPolicyOnlineTrainingChoice : defVal;
	original(self, label, extendedChoices, iconArg, 4, selectedDefault, rowId, isAction, arg8);
}

void __fastcall HookedCreateRoomAddRow(void* self, void* /*edx*/, const char* label, const char* const* choices,
	const uint32_t* icons, int count, int defVal, int rowId, uint32_t isAction, uint32_t arg8)
{
	ForwardAddRow(g_createAddRowHook.Original(), self, label, choices, icons, count, defVal, rowId, isAction, arg8,
		g_lastCreatedTraining.load());
}

void __fastcall HookedChangeRoomAddRow(void* self, void* /*edx*/, const char* label, const char* const* choices,
	const uint32_t* icons, int count, int defVal, int rowId, uint32_t isAction, uint32_t arg8)
{
	ForwardAddRow(g_changeAddRowHook.Original(), self, label, choices, icons, count, defVal, rowId, isAction, arg8,
		g_roomIsTraining.load());
}

// LTCG callers (e.g. 0x36479a -> 0x36479f) rely on CreateRoomApply/ChangeRoomApply preserving ecx.
void __stdcall HandleCreateRoomApply(void* self)
{
	reinterpret_cast<RoomApplyCallFn>(g_createApplyHook.Original())(self, nullptr);

	if (self == nullptr || !g_trainingChoiceShown.load() || !g_lastCreatedTraining.load())
		return;

	auto* const base = static_cast<uint8_t*>(self);
	uint32_t roomType = 0;
	uint8_t useAlt = 0;
	if (!TryReadDword(base + 0x0c, roomType) || roomType != 1 ||
		!TryReadMemory(&useAlt, base + 0x670, sizeof(useAlt)) || useAlt != 0)
	{
		return;
	}

	uint32_t pageVec = 0;
	uint32_t rowsBase = 0;
	if (!TryReadDword(base + 0x30, pageVec) || pageVec == 0 ||
		!TryReadDword(reinterpret_cast<const void*>(static_cast<uintptr_t>(pageVec)), rowsBase) || rowsBase == 0)
	{
		return;
	}

	TryWriteDword(reinterpret_cast<void*>(static_cast<uintptr_t>(rowsBase) + kCreateRoomApplyPolicyOffset),
		static_cast<uint32_t>(OnlineTrainingProtocol::kRoomPolicyOnlineTrainingChoice));
}

__declspec(naked) void HookedCreateRoomApply()
{
	__asm
	{
		push ecx
		push edx
		push ecx
		call HandleCreateRoomApply
		pop edx
		pop ecx
		ret
	}
}

void __stdcall HandleChangeRoomApply(void* self)
{
	reinterpret_cast<RoomApplyCallFn>(g_changeApplyHook.Original())(self, nullptr);

	if (self == nullptr || !g_trainingChoiceShown.load() || !g_roomIsTraining.load())
		return;

	auto* const base = static_cast<uint8_t*>(self);
	uint32_t roomType = 0;
	uint8_t useAlt = 0;
	if (!TryReadDword(base + 0x04, roomType) || roomType != 1 ||
		!TryReadMemory(&useAlt, base + 0x3b8, sizeof(useAlt)) || useAlt != 0)
	{
		return;
	}

	uint32_t pageVec = 0;
	uint32_t rowsBase = 0;
	if (!TryReadDword(base + 0x1c, pageVec) || pageVec == 0 ||
		!TryReadDword(reinterpret_cast<const void*>(static_cast<uintptr_t>(pageVec)), rowsBase) || rowsBase == 0)
	{
		return;
	}

	TryWriteDword(reinterpret_cast<void*>(static_cast<uintptr_t>(rowsBase) + kChangeRoomApplyPolicyOffset),
		static_cast<uint32_t>(OnlineTrainingProtocol::kRoomPolicyOnlineTrainingChoice));
}

__declspec(naked) void HookedChangeRoomApply()
{
	__asm
	{
		push ecx
		push edx
		push ecx
		call HandleChangeRoomApply
		pop edx
		pop ecx
		ret
	}
}

void __fastcall HookedCreateRoomCommit(void* self, void* /*edx*/, uint32_t a1)
{
	int* const policyPtr = FindCreateRoomPolicyValuePtr(self);
	uint32_t selected = 0;
	bool trainingSelected = false;

	if (policyPtr != nullptr && TryReadDword(policyPtr, selected))
	{
		trainingSelected = selected == static_cast<uint32_t>(OnlineTrainingProtocol::kRoomPolicyOnlineTrainingChoice);
		if (trainingSelected)
			TryWriteDword(policyPtr, static_cast<uint32_t>(kVanillaPracticeChoice));
	}

	g_lastCreatedTraining.store(trainingSelected);
	g_pendingCreateTraining.store(trainingSelected);
	g_pendingPublishMode.store(trainingSelected ? 1 : 0);

	if (trainingSelected)
		NetLog::Write("online training: creating room with Online Training policy");

	g_createCommitHook.Original()(self, a1);
}

void __fastcall HookedChangeRoomCommit(void* self, void* edx)
{
	int* const policyPtr = FindChangeRoomPolicyValuePtr(self);
	uint32_t selected = 0;
	bool trainingSelected = false;

	if (policyPtr != nullptr && TryReadDword(policyPtr, selected))
	{
		trainingSelected = selected == static_cast<uint32_t>(OnlineTrainingProtocol::kRoomPolicyOnlineTrainingChoice);
		if (trainingSelected)
			TryWriteDword(policyPtr, static_cast<uint32_t>(kVanillaPracticeChoice));
	}

	if (!g_trainingChoiceShown.load())
		trainingSelected = g_roomIsTraining.load() && selected == static_cast<uint32_t>(kVanillaPracticeChoice);

	g_pendingPublishMode.store(trainingSelected ? 1 : 0);
	g_roomIsTraining.store(trainingSelected);
	NetLog::Write("online training: room settings updated -> %s", trainingSelected ? "Online Training" : "standard");

	g_changeCommitHook.Original()(self, edx);
}

// 0x32a040 uses custom LTCG convention: ecx=x, edx=y, [esp+4]=policyIdx, [esp+8]=layer, caller cleans stack (ret).
int __stdcall HandleRoomPolicyDraw(int x, int y, int policyIdx, int layer)
{
	const uintptr_t orig = reinterpret_cast<uintptr_t>(g_roomPolicyDrawHook.Original());
	const bool overrideLabel = !ShouldHideUi() && policyIdx == OnlineTrainingProtocol::kVanillaRoomPolicyPractice &&
		g_roomIsTraining.load();

	const char** labelSlot = nullptr;
	const char* savedLabel = nullptr;
	bool swapped = false;

	if (overrideLabel)
	{
		const uintptr_t table = RvaToAddress(GameOffsets::kRoomPolicyStringTable);
		if (table != 0)
		{
			labelSlot = reinterpret_cast<const char**>(table) + kRoomPolicyPracticeTableIndex;
			if (TryReadMemory(&savedLabel, labelSlot, sizeof(savedLabel)))
			{
				const char* replacement = kChoiceLabel;
				swapped = TryWriteMemory(labelSlot, &replacement, sizeof(replacement));
			}
		}
	}

	int result = 0;
	__asm
	{
		push layer
		push policyIdx
		mov edx, y
		mov ecx, x
		call orig
		add esp, 8
		mov result, eax
	}

	if (swapped && labelSlot != nullptr)
		TryWriteMemory(labelSlot, &savedLabel, sizeof(savedLabel));

	return result;
}

__declspec(naked) void HookedRoomPolicyDraw()
{
	__asm
	{
		mov eax, [esp + 8]
		push eax
		mov eax, [esp + 8]
		push eax
		push edx
		push ecx
		call HandleRoomPolicyDraw
		ret
	}
}

uint64_t ResolveSearchRowOwner(const void* row)
{
	if (row == nullptr)
		return 0;

	uint32_t searchIdx = 0;
	if (!TryReadDword(row, searchIdx))
		return 0;

	uint32_t mgr = 0;
	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRoomSearchManagerPtr)), mgr) ||
		mgr == 0)
	{
		return 0;
	}

	uint32_t count = 0;
	uint32_t indices = 0;
	uint32_t cap = 0;
	uint32_t arr = 0;
	if (!TryReadDword(reinterpret_cast<const void*>(mgr + 0x34), count) || searchIdx >= count ||
		!TryReadDword(reinterpret_cast<const void*>(mgr + 0x38), indices) || indices == 0 ||
		!TryReadDword(reinterpret_cast<const void*>(mgr + 0x2c), cap) ||
		!TryReadDword(reinterpret_cast<const void*>(mgr + 0x30), arr) || arr == 0)
	{
		return 0;
	}

	uint32_t mapped = 0;
	if (!TryReadDword(reinterpret_cast<const void*>(indices + searchIdx * 4), mapped) || mapped >= cap)
		return 0;

	uint32_t ownerObj = 0;
	if (!TryReadDword(reinterpret_cast<const void*>(arr + mapped * 0x5c + 0x2c), ownerObj) || ownerObj == 0)
		return 0;

	uint64_t ownerId = 0;
	return TryReadMemory(&ownerId, reinterpret_cast<const void*>(ownerObj + 0x08), sizeof(ownerId)) ? ownerId : 0;
}

bool ResolveLobbyMemberSlot(int memberSlot, uint64_t& outSteamId, int& outOrderIndex)
{
	outSteamId = 0;
	outOrderIndex = -1;
	if (memberSlot < 0 || memberSlot >= GameOffsets::kLobbySlotCount)
		return false;

	const uintptr_t table = RvaToAddress(GameOffsets::kLobbySlotTable);
	if (table == 0)
		return false;

	for (int i = 0; i < GameOffsets::kLobbySlotCount; ++i)
	{
		const uintptr_t entry = table + static_cast<uintptr_t>(i) * GameOffsets::kLobbySlotStride;
		int32_t entrySlot = -1;
		int32_t state = 0;
		if (!TryReadMemory(&entrySlot, reinterpret_cast<const void*>(entry), sizeof(entrySlot)) ||
			!TryReadMemory(&state, reinterpret_cast<const void*>(entry + GameOffsets::kLobbySlotStateOffset), sizeof(state)))
		{
			continue;
		}

		if (entrySlot == memberSlot && state == 1)
		{
			uint64_t steamId = 0;
			if (!TryReadMemory(&steamId, reinterpret_cast<const void*>(entry + GameOffsets::kLobbySlotSteamIdOffset), sizeof(steamId)) ||
				steamId == 0)
			{
				return false;
			}

			outSteamId = steamId;
			outOrderIndex = i;
			return true;
		}
	}

	return false;
}

bool SeatHasMod(uint64_t steamId, uint64_t localId)
{
	return steamId == 0 || steamId == localId || ModPresence::PeerHasMod(steamId);
}

void DrawLobbyTrainingBanner(uint64_t localId)
{
	const uint64_t seat0 = RoomSeat::SeatedSteamId(0);
	const uint64_t seat1 = RoomSeat::SeatedSteamId(1);
	const bool bothReady = SeatHasMod(seat0, localId) && SeatHasMod(seat1, localId);
	const uint32_t accent = bothReady ? kTrainingColour : kWarningColour;
	const char* const text = bothReady ? kBannerReadyText : kBannerNoModText;

	GameDraw::Fill(465, 24, 350, 26, kBannerBgColour, kLobbyBannerLayer - 2);
	GameDraw::Frame(465, 24, 350, 26, accent, kLobbyBannerLayer - 1);
	DrawOutlined(GameDraw::Align_Centre, 640, 26, text, accent, kLobbyBannerLayer, kBannerFont);
}

void __fastcall HookedLobbySlotDraw(void* self, void* edx, const int* slotInfo, uintptr_t arg2)
{
	g_lobbySlotDrawHook.Original()(self, edx, slotInfo, arg2);

	if (ShouldHideUi() || !g_roomIsTraining.load() || NetLink::InSession() || NetLink::Lobby() == 0)
		return;

	if (self == nullptr || slotInfo == nullptr)
		return;

	int32_t memberSlot = -1;
	if (!TryReadMemory(&memberSlot, slotInfo, sizeof(memberSlot)) ||
		memberSlot < 0 || memberSlot >= GameOffsets::kLobbySlotCount)
	{
		return;
	}

	const uint64_t localId = g_localSteamId.load();

	if (memberSlot <= g_lastBannerSlot || g_lastBannerSlot < 0)
		DrawLobbyTrainingBanner(localId);
	g_lastBannerSlot = memberSlot;

	uint64_t steamId = 0;
	int orderIndex = -1;
	if (!ResolveLobbyMemberSlot(memberSlot, steamId, orderIndex))
		return;

	if (orderIndex != 0 && orderIndex != 1)
		return;

	const bool hasMod = SeatHasMod(steamId, localId);
	const uint32_t colour = hasMod ? kTrainingColour : kWarningColour;

	float slideX = 0.0f;
	TryReadMemory(&slideX, reinterpret_cast<const uint8_t*>(self) + GameOffsets::kLobbySlotSlideX, sizeof(slideX));
	const int slideInt = static_cast<int>(slideX);

	if (slideInt > kLobbyPanelHiddenSlideX)
	{
		const int rowY = (memberSlot + kLobbyRowBaseIndex) * kLobbyRowHeight;
		DrawOutlined(GameDraw::Align_Right, slideInt + kLobbyRowBadgeRightX, rowY + 8,
			hasMod ? kRowReadyText : kRowNoModText, colour, kLobbyBannerLayer, kSmallFont);
	}

	DrawOutlined(GameDraw::Align_Centre, kLobbyFighterX[orderIndex], kLobbyFighterY,
		hasMod ? kSeatReadyText : kSeatNoModText, colour, kLobbyBannerLayer, kBannerFont);
}

void __fastcall HookedRoomSearchRowDraw(void* self, void* edx, int visualIdx, int dataIdx, const void* row)
{
	g_searchRowDrawHook.Original()(self, edx, visualIdx, dataIdx, row);

	if (ShouldHideUi() || self == nullptr || row == nullptr ||
		visualIdx < 0 || visualIdx >= kMaxVisibleSearchRows)
	{
		return;
	}

	const uint64_t ownerId = ResolveSearchRowOwner(row);
	if (ownerId == 0 || !OnlineTrainingRoom::IsSearchOwnerTraining(ownerId))
		return;

	float slideX = 0.0f;
	TryReadMemory(&slideX, reinterpret_cast<const uint8_t*>(self) + GameOffsets::kRoomSearchSlideX, sizeof(slideX));
	const int baseY = visualIdx * kSearchRowHeight;
	DrawOutlined(GameDraw::Align_Right, static_cast<int>(slideX) + kSearchRightX, baseY + 94,
		kSearchBadgeText, kTrainingColour, kSearchBadgeLayer, kBannerFont);
}

bool IsLobbyTrainingData(const char* value)
{
	return value != nullptr && strcmp(value, OnlineTrainingProtocol::kLobbyValueOn) == 0;
}

void RefreshSearchTrainingCache(DWORD now)
{
	if (g_lastSearchScanMs != 0 && now - g_lastSearchScanMs < kSearchScanIntervalMs)
		return;

	g_lastSearchScanMs = now;

	uint32_t lobbyCount = 0;
	const uintptr_t countAddr = RvaToAddress(GameOffsets::kSessionManagerLobbyCount);
	if (countAddr == 0 || !TryReadDword(reinterpret_cast<const void*>(countAddr), lobbyCount))
		return;

	const int limit = lobbyCount > static_cast<uint32_t>(kMaxSearchLobbies)
		? kMaxSearchLobbies
		: static_cast<int>(lobbyCount);

	uint64_t owners[kMaxSearchLobbies] = {};
	int found = 0;

	for (int i = 0; i < limit; ++i)
	{
		const uint64_t lobby = SteamInterfaces::GetLobbyByIndex(i);
		if (lobby == 0)
			continue;

		const char* const flag = SteamInterfaces::GetLobbyData(lobby, OnlineTrainingProtocol::kLobbyKey);
		if (!IsLobbyTrainingData(flag))
			continue;

		const uint64_t owner = SteamInterfaces::GetLobbyOwner(lobby);
		if (owner != 0 && found < kMaxSearchLobbies)
			owners[found++] = owner;
	}

	AcquireSRWLockExclusive(&g_searchLock);
	g_searchOwnerCount = found;
	if (found > 0)
		memcpy(g_searchOwners, owners, static_cast<size_t>(found) * sizeof(uint64_t));
	ReleaseSRWLockExclusive(&g_searchLock);
}

}

bool OnlineTrainingRoom::Install()
{
	if (IsLive())
		return true;

	const bool h1 = g_createAddRowHook.InstallRva(GameOffsets::kFnCreateRoomAddRow, &HookedCreateRoomAddRow);
	const bool h2 = g_changeAddRowHook.InstallRva(GameOffsets::kFnChangeRoomAddRow, &HookedChangeRoomAddRow);
	const bool h3 = g_createApplyHook.InstallRva(GameOffsets::kFnCreateRoomApply, &HookedCreateRoomApply);
	const bool h4 = g_changeApplyHook.InstallRva(GameOffsets::kFnChangeRoomApply, &HookedChangeRoomApply);
	const bool h5 = g_createCommitHook.InstallRva(GameOffsets::kFnCreateRoomCommit, &HookedCreateRoomCommit);
	const bool h6 = g_changeCommitHook.InstallRva(GameOffsets::kFnChangeRoomCommit, &HookedChangeRoomCommit);
	const bool h7 = g_lobbySlotDrawHook.InstallRva(GameOffsets::kFnLobbySlotDraw, &HookedLobbySlotDraw);
	const bool h8 = g_searchRowDrawHook.InstallRva(GameOffsets::kFnRoomSearchRowDraw, &HookedRoomSearchRowDraw);
	const bool h9 = g_roomPolicyDrawHook.InstallRva(GameOffsets::kFnRoomPolicyDraw, &HookedRoomPolicyDraw);

	const bool ok = h1 && h2 && h3 && h4 && h5 && h6 && h7 && h8 && h9;
	LOG("OnlineTrainingRoom: hooks %s (add=%d/%d apply=%d/%d commit=%d/%d draw=%d/%d/%d)",
		ok ? "installed" : "partially failed", h1, h2, h3, h4, h5, h6, h7, h8, h9);
	return ok;
}

bool OnlineTrainingRoom::IsLive()
{
	return g_createAddRowHook.IsLive() && g_changeAddRowHook.IsLive() &&
		g_createCommitHook.IsLive() && g_changeCommitHook.IsLive() &&
		g_lobbySlotDrawHook.IsLive() && g_searchRowDrawHook.IsLive();
}

void OnlineTrainingRoom::Tick(const NetLink::Snapshot& snapshot)
{
	const DWORD now = GetTickCount();

	if (snapshot.lobby == 0)
	{
		if (g_workerLastLobby != 0)
		{
			g_workerLastLobby = 0;
			g_activeLobby.store(0);
			g_lobbyOwnerId.store(0);
			g_roomIsTraining.store(false);
		}

		RefreshSearchTrainingCache(now);
		return;
	}

	const bool lobbyChanged = snapshot.lobby != g_workerLastLobby;
	if (lobbyChanged)
	{
		g_workerLastLobby = snapshot.lobby;
		g_activeLobby.store(snapshot.lobby);
		g_lastLobbyPollMs = 0;
	}

	const uint64_t localId = SteamInterfaces::GetLocalSteamId();
	if (localId != 0)
		g_localSteamId.store(localId);
	const uint64_t ownerId = SteamInterfaces::GetLobbyOwner(snapshot.lobby);
	g_lobbyOwnerId.store(ownerId);
	const bool isOwner = localId != 0 && ownerId == localId;

	if (isOwner)
	{
		int publishMode = g_pendingPublishMode.exchange(-1);
		if (lobbyChanged && g_pendingCreateTraining.exchange(false))
			publishMode = 1;

		if (publishMode == 0 || publishMode == 1)
		{
			const char* const val = publishMode == 1
				? OnlineTrainingProtocol::kLobbyValueOn
				: OnlineTrainingProtocol::kLobbyValueOff;
			if (SteamInterfaces::SetLobbyData(snapshot.lobby, OnlineTrainingProtocol::kLobbyKey, val))
			{
				g_roomIsTraining.store(publishMode == 1);
				NetLog::Write("online training: published %s=%s for lobby %llu",
					OnlineTrainingProtocol::kLobbyKey, val, static_cast<unsigned long long>(snapshot.lobby));
			}
			else
			{
				g_pendingPublishMode.store(publishMode);
			}
		}
	}
	else if (lobbyChanged)
	{
		g_pendingCreateTraining.store(false);
		g_pendingPublishMode.store(-1);
	}

	if (!lobbyChanged && g_lastLobbyPollMs != 0 && now - g_lastLobbyPollMs < kLobbyPollIntervalMs)
		return;

	g_lastLobbyPollMs = now;
	const bool training = IsLobbyTrainingData(
		SteamInterfaces::GetLobbyData(snapshot.lobby, OnlineTrainingProtocol::kLobbyKey));
	const bool prev = g_roomIsTraining.exchange(training);

	if (training != prev)
	{
		NetLog::Write("online training: room %llu training mode -> %s",
			static_cast<unsigned long long>(snapshot.lobby), training ? "ON" : "OFF");
	}
}

bool OnlineTrainingRoom::IsTrainingRoom()
{
	return g_activeLobby.load() != 0 && g_roomIsTraining.load();
}

bool OnlineTrainingRoom::IsSearchOwnerTraining(uint64_t ownerSteamId)
{
	if (ownerSteamId == 0)
		return false;

	bool match = false;
	AcquireSRWLockShared(&g_searchLock);
	for (int i = 0; i < g_searchOwnerCount; ++i)
	{
		if (g_searchOwners[i] == ownerSteamId)
		{
			match = true;
			break;
		}
	}
	ReleaseSRWLockShared(&g_searchLock);
	return match;
}

uint64_t OnlineTrainingRoom::LocalSteamId()
{
	return g_localSteamId.load();
}

uint64_t OnlineTrainingRoom::LobbyOwnerSteamId()
{
	return g_lobbyOwnerId.load();
}
