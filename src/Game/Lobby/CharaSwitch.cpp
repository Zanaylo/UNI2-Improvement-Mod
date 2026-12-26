#include "Game/Lobby/CharaSwitch.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/SceneWatch.h"
#include "Game/Lobby/CharaSwitchRule.h"
#include "Game/Lobby/RematchFighters.h"
#include "Game/Lobby/RoomSeats.h"
#include "Game/Menus/MenuInput.h"
#include "Game/Patches/GamePatches.h"
#include "Hooks/GameHook.h"
#include "Network/ModPresence.h"
#include "Network/NetLog.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>

namespace {

using namespace CharaSwitchRule;

constexpr int kRoomMenuKind = 4;
constexpr int kSides = 2;
constexpr int kLabelWord = 0x3c;
constexpr int kHelpWord = 0x3d;
constexpr int kRematch = 0;
constexpr int kNoItem = -1;

struct MenuItem
{
	uint32_t head;
	char* label;
	char* help;
	int value;
	uint8_t rest[0x24];
};

static_assert(sizeof(MenuItem) == 0x34, "the game copies the whole item");

struct ItemList
{
	MenuItem** first;
	MenuItem** last;
	MenuItem** capacity;
};

struct Menu
{
	uint8_t head[0x28];
	int kind;
	uint8_t body[0x110];
	ItemList items;
};

static_assert(offsetof(Menu, items) == 0x13c, "end menu layout");

struct MenuSide
{
	Menu* menu;
	int side;
	uint8_t body[0x24];
	int cursor;
};

static_assert(offsetof(MenuSide, cursor) == 0x2c, "end menu side layout");

struct DialogInput
{
	int mode;
	uint32_t players;
	int repeat;
	int lever;
	int confirm;
	int cancel;
	int extra;
};

typedef int(__fastcall* MenuItemsFn)(Menu* menu, void* unused);
typedef void(__fastcall* MenuSideFn)(MenuSide* side, void* unused);
typedef void(__fastcall* DialogInputFn)(DialogInput* input, void* unused, int reserved);

typedef void(__fastcall* ItemFn)(MenuItem* item);
typedef void(__thiscall* ItemTextFn)(MenuItem* item, const char* text);
typedef void(__thiscall* ItemAddFn)(ItemList* list, MenuItem* item);
typedef const char*(__fastcall* WordFn)(int index);
typedef void(__cdecl* RoomIdleFn)();
typedef int(__stdcall* SetReadyFn)(int member, int ready);

GameHook<MenuItemsFn> g_itemsHook("AfterMatchMenuItems");
GameHook<MenuSideFn> g_sideHook("AfterMatchMenuSide");
GameHook<DialogInputFn> g_inputHook("MenuDialogInput");
GameHook<RoomIdleFn> g_idleHook("RoomIdleStep");
GameHook<SetReadyFn> g_readyHook("RoomSetReady");

Flow g_flow;
Menu* g_menu = nullptr;
int g_item = kNoItem;
bool g_ownSide = false;
bool g_switching = false;

template <typename Fn>
Fn Game(uintptr_t rva)
{
	return reinterpret_cast<Fn>(CodeSignatures::Address(rva));
}

template <typename T>
T& At(uintptr_t rva)
{
	return *reinterpret_cast<T*>(RvaToAddress(rva));
}

constexpr uintptr_t kCalls[] = {
	GameOffsets::kFnMenuDialogItemInit, GameOffsets::kFnMenuDialogItemLabel, GameOffsets::kFnMenuDialogItemHelp,
	GameOffsets::kFnMenuDialogItemAdd, GameOffsets::kFnMenuDialogItemFree, GameOffsets::kFnMenuDialogWord,
};

bool CallsAreKnown()
{
	return std::all_of(std::begin(kCalls), std::end(kCalls),
		[](uintptr_t rva) { return IsAddressInGameModule(CodeSignatures::Address(rva)); });
}

int LocalSide()
{
	return At<int>(GameOffsets::kMatchLocalSide);
}

int NewestOfficial()
{
	int newest = 0;

	for (int i = 0; i < GamePatches::Count(); ++i)
	{
		const GamePatches::Patch* const patch = GamePatches::Get(i);

		if (patch != nullptr && patch->ruleset == BalanceRules::Ruleset::Uni2)
			newest = (std::max)(newest, patch->version);
	}

	return newest;
}

PatchInfo LoadedPatch()
{
	const GamePatches::Patch* const patch = GamePatches::Get(GamePatches::ActiveIndex());

	if (patch == nullptr)
		return {};

	return { true, patch->ruleset == BalanceRules::Ruleset::Uni2, patch->version };
}

bool Offers(const Menu& menu)
{
	const int side = LocalSide();
	const int items = static_cast<int>(menu.items.last - menu.items.first);

	const auto offers = [&](bool everyoneReloads) {
		return ShouldOffer({ menu.kind == kRoomMenuKind, side >= 0 && side < kSides, everyoneReloads, items },
			LoadedPatch(), NewestOfficial());
	};

	if (offers(RematchFighters::EveryoneReloads()))
		return true;

	if (offers(true))
		NetLog::Write("end menu: no Return to Character Select, the other player's mod is older");

	return false;
}

// The item carries Rematch's own value: the peer and the room only ever hear about a rematch.
void AddItem(Menu& menu)
{
	const WordFn word = Game<WordFn>(GameOffsets::kFnMenuDialogWord);
	MenuItem item = {};

	Game<ItemFn>(GameOffsets::kFnMenuDialogItemInit)(&item);
	Game<ItemTextFn>(GameOffsets::kFnMenuDialogItemLabel)(&item, word(kLabelWord));
	Game<ItemTextFn>(GameOffsets::kFnMenuDialogItemHelp)(&item, word(kHelpWord));
	item.value = kRematch;
	Game<ItemAddFn>(GameOffsets::kFnMenuDialogItemAdd)(&menu.items, &item);
	Game<ItemFn>(GameOffsets::kFnMenuDialogItemFree)(&item);

	std::swap(menu.items.last[-1], menu.items.last[-2]);
	g_item = static_cast<int>(menu.items.last - menu.items.first) - 2;
}

void EndSwitch()
{
	if (!g_flow.IsActive())
		return;

	g_flow.Cancel();
	ModPresence::AnnounceChoosing(false);
}

int __fastcall HookedItems(Menu* menu, void* unused)
{
	const int result = g_itemsHook.Original()(menu, unused);

	g_menu = menu;
	g_item = kNoItem;
	EndSwitch();
	g_switching = false;

	if (!Offers(*menu))
		return result;

	AddItem(*menu);
	NetLog::Write("end menu: Return to Character Select offered");
	return result;
}

void __fastcall HookedSide(MenuSide* side, void* unused)
{
	g_ownSide = side->menu == g_menu && side->side == LocalSide() && side->cursor == g_item;
	g_sideHook.Original()(side, unused);
	g_ownSide = false;
}

void __fastcall HookedInput(DialogInput* input, void* unused, int reserved)
{
	g_inputHook.Original()(input, unused, reserved);

	if (!g_ownSide || input->confirm == 0 || g_flow.IsActive())
		return;

	g_flow.Want();
	g_switching = true;

	// The room owner makes both seats ready on its first frame back, so it has to know before that.
	if (!ModPresence::AnnounceChoosing(true))
		NetLog::Write("end menu: could not tell the room about the character select");

	NetLog::Write("end menu: rematch with a new character");
}

bool IsRematch()
{
	const int choice = At<int>(GameOffsets::kRoomMemberChoice);

	if (choice == GameOffsets::kRoomChoiceRematch)
		return true;

	return choice < 0 && At<int>(GameOffsets::kRoomTaskState) > GameOffsets::kRoomTaskIdle &&
		At<int>(GameOffsets::kRoomMemberChoiceLast) == GameOffsets::kRoomChoiceRematch;
}

bool IsChoosing(uint16_t member)
{
	if (member >= GameOffsets::kRoomMembers)
		return false;

	if (member == RoomSeats::LocalMember() && g_flow.IsActive())
		return true;

	const uintptr_t record = member * GameOffsets::kRoomMemberNetStride;

	return At<uint8_t>(GameOffsets::kRoomMemberInSelect + record) != 0 ||
		At<uint8_t>(GameOffsets::kRoomMemberBackFromSelect + record) != 0 ||
		ModPresence::IsChoosing(RoomSeats::SteamIdOf(member));
}

bool SomeoneIsChoosing()
{
	return IsChoosing(RoomSeats::MemberAt(0)) || IsChoosing(RoomSeats::MemberAt(1));
}

bool SeatsAreReady()
{
	return At<uint8_t>(GameOffsets::kRoomSeatReady) != 0 && At<uint8_t>(GameOffsets::kRoomSeatReady + 1) != 0;
}

Room RoomNow()
{
	return { At<int>(GameOffsets::kRoomTaskState) == GameOffsets::kRoomTaskIdle, IsRematch(), SeatsAreReady(),
		At<uint8_t>(GameOffsets::kRoomLeaveSeatActive) != 0, At<uint8_t>(GameOffsets::kRoomInSelect) != 0 };
}

void OpenSelect()
{
	At<int>(GameOffsets::kRoomSelectResult) = GameOffsets::kRoomSelectNewProfile;
	At<int>(GameOffsets::kRoomLeaveSeatKind) = GameOffsets::kRoomLeaveSeatToSelect;
	At<int>(GameOffsets::kRoomLeaveSeatIcon) = GameOffsets::kRoomLoadingIcon;
	At<int>(GameOffsets::kRoomLeaveSeatActive) = 1;
	At<int>(GameOffsets::kRoomLeaveSeatStep) = GameOffsets::kRoomLeaveSeatFirstStep;
	NetLog::Write("rematch: opening the character select");
}

void StepSwitch()
{
	const Room room = RoomNow();

	switch (g_flow.Step(room))
	{
	case Action::OpenSelect:
		OpenSelect();
		return;
	case Action::Finish:
		ModPresence::AnnounceChoosing(false);
		NetLog::Write("rematch: the character select is over (rematch %d, seats ready %d)", room.rematch, room.bothReady);
		return;
	default:
		return;
	}
}

void OfferToLeave()
{
	MenuInput::State input = {};

	if (g_switching || At<int>(GameOffsets::kRoomQuestion) != GameOffsets::kRoomQuestionNone ||
		!MenuInput::ReadShared(input) || !input.cancel)
	{
		return;
	}

	At<int>(GameOffsets::kRoomQuestionAnswer) = GameOffsets::kRoomQuestionUnanswered;
	At<int>(GameOffsets::kRoomQuestion) = GameOffsets::kRoomQuestionLeave;
}

void __cdecl HookedIdle()
{
	StepSwitch();

	if (IsRematch() && SomeoneIsChoosing())
	{
		RematchFighters::ForgetLoaded();
		OfferToLeave();
	}

	g_idleHook.Original()();
}

// Both seats ready can no longer be undone and the match starts a 60 s countdown to a room error.
int __stdcall HookedReady(int member, int ready)
{
	if (ready == 1 && IsRematch() && SomeoneIsChoosing())
		return 0;

	return g_readyHook.Original()(member, ready);
}

}

bool CharaSwitch::Install()
{
	if (!CallsAreKnown())
	{
		LOG("CharaSwitch: this game version does not have the end menu this build knows, the item stays off");
		return false;
	}

	return g_idleHook.InstallRva(GameOffsets::kFnRoomIdleStep, &HookedIdle) &&
		g_readyHook.InstallRva(GameOffsets::kFnRoomSetReady, &HookedReady) &&
		g_inputHook.InstallRva(GameOffsets::kFnMenuDialogInput, &HookedInput) &&
		g_sideHook.InstallRva(GameOffsets::kFnAfterMatchMenuSide, &HookedSide) &&
		g_itemsHook.InstallRva(GameOffsets::kFnAfterMatchMenuItems, &HookedItems);
}

CharaSwitch::Wait CharaSwitch::Waiting()
{
	if (!g_itemsHook.IsLive() || SceneWatch::Current() != GameOffsets::kSceneNetwork || !IsRematch() ||
		At<int>(GameOffsets::kRoomQuestion) != GameOffsets::kRoomQuestionNone)
	{
		return Wait::None;
	}

	if (g_switching)
		return Wait::Passing;

	return SomeoneIsChoosing() ? Wait::ForOther : Wait::None;
}
