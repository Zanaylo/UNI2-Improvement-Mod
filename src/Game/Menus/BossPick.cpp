#include "Game/Menus/BossPick.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/BossRules.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/SceneWatch.h"
#include "Game/Menus/MenuInput.h"
#include "Game/Menus/MenuKeys.h"
#include "Game/Patches/GamePatches.h"
#include "Hooks/GameHook.h"

#include <Windows.h>

#include <cstdint>

namespace {

typedef void(__fastcall* InputFn)(void* self, void* unused);

GameHook<InputFn> g_inputHook("CharaSelectInput");

BossRules::KeyPress g_key;
BossRules::ConfirmGuard g_guards[BossRules::kSides];

uintptr_t SideBlock(int side)
{
	return RvaToAddress(GameOffsets::kCharaSelectSides) + side * GameOffsets::kCharaSelectSideStride;
}

uint32_t Field(int side, uintptr_t field)
{
	uint32_t value = 0;
	TryReadDword(reinterpret_cast<const void*>(SideBlock(side) + field), value);

	return value;
}

int Controller(int side)
{
	uint32_t controller = 0;
	TryReadDword(reinterpret_cast<const void*>(SideBlock(side) - GameOffsets::kCharaSelectSideControllerBefore),
		controller);

	return static_cast<int>(controller);
}

bool IsReachable(int side)
{
	uint32_t own = 0;

	return !GameState::IsNetworkSelection() ||
		(TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kMatchSideFlag)), own) &&
			own == static_cast<uint32_t>(side));
}

BossRules::Side SideOf(int side)
{
	return { static_cast<int>(Field(side, GameOffsets::kCharaSelectSideChara)), Controller(side),
		BossPick::IsPicking(side) };
}

bool TakesInput()
{
	const uintptr_t takes = CodeSignatures::Address(GameOffsets::kFnCharaSelectTakesInput);

	uint32_t dialog = 0;

	return TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kCharaSelectDialog)), dialog) &&
		dialog == 0 && IsAddressInGameModule(takes) &&
		reinterpret_cast<int(__cdecl*)()>(takes)() != 0;
}

bool OwnsKeyboard(int player)
{
	uint32_t slot = GameOffsets::kInputPadSlotNone;

	return TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kInputPadSlots) +
		player * sizeof(uint32_t)), slot) && slot == GameOffsets::kKeyboardPort;
}

bool PadPressed(int player)
{
	MenuInput::State input = {};
	MenuInput::Read(player, input);

	return input.shortcut;
}

void Toggle(int side)
{
	const uint32_t extra = BossRules::Toggled(Field(side, GameOffsets::kCharaSelectSideExtra));

	*reinterpret_cast<uint32_t*>(SideBlock(side) + GameOffsets::kCharaSelectSideExtra) = extra;
	LOG("BossPick: player %d turned boss Hilda %s", side + 1, (extra & BossRules::kFlag) != 0 ? "on" : "off");
}

uint32_t& Presses(int player)
{
	return *reinterpret_cast<uint32_t*>(RvaToAddress(GameOffsets::kCharaSelectInputs) +
		player * GameOffsets::kCharaSelectInputStride + GameOffsets::kCharaSelectInputPressed);
}

void Take(int player, int side, bool keyPressed, int key)
{
	uint32_t& presses = Presses(player);
	const bool cancels = (presses & GameOffsets::kCharaSelectInputCancel) != 0;

	if (cancels || side == BossRules::kNoSide || (!keyPressed && !PadPressed(player)))
		return;

	Toggle(side);

	if (!keyPressed || MenuKeys::IsBattleKey(key))
		g_guards[player].Arm();
}

void DropConfirm(int player)
{
	if (g_guards[player].Blocks())
		Presses(player) &= ~GameOffsets::kCharaSelectInputConfirm;
}

void __fastcall HookedInput(void* self, void* unused)
{
	g_inputHook.Original()(self, unused);

	// The menu keys of the keyboard never reach this screen, only its battle keys do.
	const int key = MenuKeys::KeyboardKey(GameOffsets::kMenuKeyShortcut);
	const bool keyPressed = g_key.Pressed(key != MenuKeys::kUnbound && (GetKeyState(key) & 0x8000) != 0);

	if (BossPick::PickedRuleset() != BalanceRules::Ruleset::Arcade || !TakesInput())
		return;

	for (int player = 0; player < BossRules::kSides; ++player)
	{
		Take(player, BossRules::PickSide(player, SideOf(0), SideOf(1)), keyPressed && OwnsKeyboard(player), key);
		DropConfirm(player);
	}
}

}

bool BossPick::Install()
{
	return g_inputHook.InstallRva(GameOffsets::kFnCharaSelectInput, &HookedInput);
}

BalanceRules::Ruleset BossPick::PickedRuleset()
{
	if (!GameState::IsNetworkSelection())
		return BalanceRules::ActiveRuleset();

	const GamePatches::Patch* const chosen = GamePatches::Get(GamePatches::ChosenIndex());

	return chosen != nullptr ? chosen->ruleset : BalanceRules::Ruleset::Uni2;
}

bool BossPick::IsOffered(int side)
{
	return SceneWatch::Current() == GameOffsets::kSceneCharaSelect && IsReachable(side) &&
		BossRules::HasBoss(PickedRuleset(), static_cast<int>(Field(side, GameOffsets::kCharaSelectSideChara)));
}

bool BossPick::IsOn(int side)
{
	return (Field(side, GameOffsets::kCharaSelectSideExtra) & BossRules::kFlag) != 0;
}

bool BossPick::IsPicking(int side)
{
	return Controller(side) >= 0 &&
		Field(side, GameOffsets::kCharaSelectSideState) == GameOffsets::kCharaSelectSidePicking;
}

bool BossPick::IsSelectionOver()
{
	return Field(0, GameOffsets::kCharaSelectSideState) == GameOffsets::kCharaSelectSideDone &&
		Field(1, GameOffsets::kCharaSelectSideState) == GameOffsets::kCharaSelectSideDone;
}
