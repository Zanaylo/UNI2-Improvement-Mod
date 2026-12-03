#pragma once

#include <cstddef>

namespace Hotkeys
{
	constexpr int kSaveSlotCount = 10;

	enum Action
	{
		Action_ToggleOverlay,
		Action_ToggleHitbox,
		Action_ToggleFrameMeter,
		Action_FreezeFrame,
		Action_StepForward,
		Action_NextPalette,
		Action_PreviousPalette,
		Action_HideHud,
		Action_HideFighters,
		Action_RestartGame,
		Action_SaveState,
		Action_LoadState,
		Action_NextSaveSlot,
		Action_PrevSaveSlot,
		Action_Count,
	};

	enum SaveSlotAction
	{
		SaveSlotAction_Select,
		SaveSlotAction_Save,
		SaveSlotAction_Load,
		SaveSlotAction_Count,
	};

	enum ModifierBits : unsigned
	{
		Mod_None  = 0,
		Mod_Fn    = 1u << 0,
		Mod_Ctrl  = 1u << 1,
		Mod_Shift = 1u << 2,
		Mod_Alt   = 1u << 3,
	};

	enum SaveSlotPreset
	{
		SaveSlotPreset_FKeys,
		SaveSlotPreset_Digits,
		SaveSlotPreset_Numpad,
		SaveSlotPreset_Clear,
	};

	void Load();

	const char* GetLabel(Action action);
	const char* GetSettingKey(Action action);

	int GetKey(Action action);
	bool GetKeyNeedsFunction(Action action);
	bool GetKeyNeedsCtrl(Action action);
	bool GetKeyNeedsShift(Action action);
	int GetPadButton(Action action);

	void SetKey(Action action, int key, bool needsFunction, bool needsCtrl, bool needsShift);
	void SetPadButton(Action action, int button);

	int GetFunctionKey();
	void SetFunctionKey(int key);

	int GetFunctionButton();
	void SetFunctionButton(int button);

	const char* GetSaveSlotActionLabel(SaveSlotAction action);
	const char* GetSaveSlotActionSettingKey(SaveSlotAction action);
	bool GetSaveSlotActionEnabled(SaveSlotAction action);
	unsigned GetSaveSlotActionMods(SaveSlotAction action);
	void SetSaveSlotAction(SaveSlotAction action, bool enabled, unsigned mods);

	int GetSaveSlotKey(int slot);
	void SetSaveSlotKey(int slot, int key);
	void ApplySaveSlotPreset(SaveSlotPreset preset);

	void FormatShortcut(int key, unsigned mods, char* out, size_t size);

	void Poll();
	bool Pressed(Action action);
	bool Repeating(Action action, unsigned delayMs, unsigned intervalMs);
	bool SaveSlotActionPressed(SaveSlotAction action, int slot);
}
