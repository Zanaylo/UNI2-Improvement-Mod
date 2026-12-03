#include "Core/Config/Hotkeys.h"

#include "Core/Config/interfaces.h"
#include "Core/Config/keycodes.h"
#include "Core/Input/PadInput.h"
#include "Core/Config/Settings.h"
#include "Core/utils.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>

namespace {

constexpr const char* kKeySection = "Keybinds";
constexpr const char* kPadSection = "PadKeybinds";
constexpr const char* kFunctionPrefix = "Fn+";
constexpr const char* kCtrlPrefix = "Ctrl+";
constexpr const char* kShiftPrefix = "Shift+";

struct Entry
{
	const char* label;
	const char* key;
	int* value;
	const std::string* keyText;
	const std::string* padText;
};

struct SaveSlotActionEntry
{
	const char* label;
	const char* settingKey;
	const std::string* text;
};

Entry g_entries[Hotkeys::Action_Count] = {};

bool g_needsFunction[Hotkeys::Action_Count] = {};
bool g_needsCtrl[Hotkeys::Action_Count] = {};
bool g_needsShift[Hotkeys::Action_Count] = {};
bool g_keyPressed[Hotkeys::Action_Count] = {};
int g_padButton[Hotkeys::Action_Count] = {};

SaveSlotActionEntry g_slotActions[Hotkeys::SaveSlotAction_Count] = {};
bool g_slotActionEnabled[Hotkeys::SaveSlotAction_Count] = {};
unsigned g_slotActionMods[Hotkeys::SaveSlotAction_Count] = {};

const char* const kSaveSlotKeyNames[Hotkeys::kSaveSlotCount] = {
	"SaveSlot1Key", "SaveSlot2Key", "SaveSlot3Key", "SaveSlot4Key", "SaveSlot5Key",
	"SaveSlot6Key", "SaveSlot7Key", "SaveSlot8Key", "SaveSlot9Key", "SaveSlot10Key",
};
int g_saveSlotKey[Hotkeys::kSaveSlotCount] = {};
bool g_saveSlotPressed[Hotkeys::kSaveSlotCount] = {};

int g_functionButton = PadInput::kNone;

std::string Lowered(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(),
		[](unsigned char c) { return static_cast<char>(std::tolower(c)); });

	return text;
}

std::string Trimmed(const std::string& text)
{
	const size_t first = text.find_first_not_of(" \t");
	if (first == std::string::npos)
		return std::string();

	const size_t last = text.find_last_not_of(" \t");
	return text.substr(first, last - first + 1);
}

bool HasPrefix(const std::string& text, const char* prefix)
{
	return Lowered(text).find(Lowered(prefix)) != std::string::npos;
}

bool IsCtrlKey(int key)
{
	return key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL;
}

bool IsShiftKey(int key)
{
	return key == VK_SHIFT || key == VK_LSHIFT || key == VK_RSHIFT;
}

bool IsAltKey(int key)
{
	return key == VK_MENU || key == VK_LMENU || key == VK_RMENU;
}

bool Valid(Hotkeys::Action action)
{
	return action >= 0 && action < Hotkeys::Action_Count;
}

bool ValidSlotAction(Hotkeys::SaveSlotAction action)
{
	return action >= 0 && action < Hotkeys::SaveSlotAction_Count;
}

bool ValidSlot(int slot)
{
	return slot >= 0 && slot < Hotkeys::kSaveSlotCount;
}

bool FunctionKeyHeld()
{
	const int key = g_modVals.functionKey;

	return IsHotkeyHeld(key);
}

bool ModifiersMatch(int key, bool needsFn, bool needsCtrl, bool needsShift, bool needsAlt)
{
	if (needsFn != FunctionKeyHeld())
		return false;

	if (!IsCtrlKey(key) && !IsCtrlKey(g_modVals.functionKey) && needsCtrl != IsHotkeyHeld(VK_CONTROL))
		return false;

	if (!IsShiftKey(key) && !IsShiftKey(g_modVals.functionKey) && needsShift != IsHotkeyHeld(VK_SHIFT))
		return false;

	if (!IsAltKey(key) && !IsAltKey(g_modVals.functionKey) && needsAlt != IsHotkeyHeld(VK_MENU))
		return false;

	return true;
}

bool KeyGatePasses(Hotkeys::Action action)
{
	return ModifiersMatch(*g_entries[action].value,
		g_needsFunction[action], g_needsCtrl[action], g_needsShift[action], false);
}

bool PadGatePasses()
{
	return HotkeyFocus() && g_functionButton != PadInput::kNone &&
		PadInput::IsDown(g_functionButton);
}

std::string KeyTextFor(int key, bool needsFunction, bool needsCtrl, bool needsShift)
{
	return std::string(needsFunction ? kFunctionPrefix : "") +
		(needsCtrl ? kCtrlPrefix : "") +
		(needsShift ? kShiftPrefix : "") +
		GetNameFromVirtualKey(key);
}

void ParseModifierSpec(const std::string& raw, bool& outEnabled, unsigned& outMods)
{
	outEnabled = false;
	outMods = Hotkeys::Mod_None;

	const std::string lower = Lowered(Trimmed(raw));
	if (lower.empty() || lower == "off" || lower == "disabled")
		return;

	if (lower == "none" || lower == "direct")
	{
		outEnabled = true;
		return;
	}

	unsigned mods = Hotkeys::Mod_None;
	size_t start = 0;

	while (start <= lower.size())
	{
		const size_t plus = lower.find('+', start);
		const std::string token = Trimmed(plus == std::string::npos
			? lower.substr(start)
			: lower.substr(start, plus - start));

		if (token == "fn")
			mods |= Hotkeys::Mod_Fn;
		else if (token == "ctrl" || token == "control")
			mods |= Hotkeys::Mod_Ctrl;
		else if (token == "shift")
			mods |= Hotkeys::Mod_Shift;
		else if (token == "alt")
			mods |= Hotkeys::Mod_Alt;

		if (plus == std::string::npos)
			break;
		start = plus + 1;
	}

	if (mods == Hotkeys::Mod_None)
		return;

	outEnabled = true;
	outMods = mods;
}

std::string FormatModifierSpec(bool enabled, unsigned mods)
{
	if (!enabled)
		return "Off";

	if (mods == Hotkeys::Mod_None)
		return "None";

	std::string text;
	auto append = [&text](const char* token)
	{
		if (!text.empty())
			text += '+';
		text += token;
	};

	if ((mods & Hotkeys::Mod_Fn) != 0)
		append("Fn");
	if ((mods & Hotkeys::Mod_Ctrl) != 0)
		append("Ctrl");
	if ((mods & Hotkeys::Mod_Shift) != 0)
		append("Shift");
	if ((mods & Hotkeys::Mod_Alt) != 0)
		append("Alt");

	return text;
}

}

void Hotkeys::Load()
{
	g_entries[Action_ToggleOverlay] = { "Open this window", "ToggleOverlay",
		&g_modVals.toggleOverlayKey, &g_settings.toggleOverlayKey, &g_settings.padToggleOverlay };
	g_entries[Action_ToggleHitbox] = { "Hitbox viewer", "ToggleHitboxOverlay",
		&g_modVals.toggleHitboxKey, &g_settings.toggleHitboxKey, &g_settings.padToggleHitbox };
	g_entries[Action_ToggleFrameMeter] = { "Frame meter", "ToggleFrameMeter",
		&g_modVals.toggleFrameMeterKey, &g_settings.toggleFrameMeterKey,
		&g_settings.padToggleFrameMeter };
	g_entries[Action_FreezeFrame] = { "Pause and resume", "FreezeFrame",
		&g_modVals.freezeFrameKey, &g_settings.freezeFrameKey, &g_settings.padFreezeFrame };
	g_entries[Action_StepForward] = { "Next frame", "StepForward",
		&g_modVals.stepForwardKey, &g_settings.stepForwardKey, &g_settings.padStepForward };
	g_entries[Action_NextPalette] = { "Next palette", "NextPalette",
		&g_modVals.nextPaletteKey, &g_settings.nextPaletteKey, &g_settings.padNextPalette };
	g_entries[Action_PreviousPalette] = { "Previous palette", "PreviousPalette",
		&g_modVals.prevPaletteKey, &g_settings.prevPaletteKey, &g_settings.padPrevPalette };
	g_entries[Action_HideHud] = { "Hide the HUD", "HideHud",
		&g_modVals.hideHudKey, &g_settings.hideHudKey, &g_settings.padHideHud };
	g_entries[Action_HideFighters] = { "Hide characters and effects", "HideFighters",
		&g_modVals.hideFightersKey, &g_settings.hideFightersKey, &g_settings.padHideFighters };
	g_entries[Action_RestartGame] = { "Restart the game", "RestartGame",
		&g_modVals.restartGameKey, &g_settings.restartGameKey, &g_settings.padRestartGame };
	g_entries[Action_SaveState] = { "Save state (selected slot)", "SaveState",
		&g_modVals.saveStateKey, &g_settings.saveStateKey, &g_settings.padSaveState };
	g_entries[Action_LoadState] = { "Load state (selected slot)", "LoadState",
		&g_modVals.loadStateKey, &g_settings.loadStateKey, &g_settings.padLoadState };
	g_entries[Action_NextSaveSlot] = { "Next save state slot", "NextSaveStateSlot",
		&g_modVals.nextSaveSlotKey, &g_settings.nextSaveSlotKey, &g_settings.padNextSaveSlot };
	g_entries[Action_PrevSaveSlot] = { "Previous save state slot", "PrevSaveStateSlot",
		&g_modVals.prevSaveSlotKey, &g_settings.prevSaveSlotKey, &g_settings.padPrevSaveSlot };

	for (int i = 0; i < Action_Count; ++i)
	{
		g_needsFunction[i] = HasPrefix(*g_entries[i].keyText, kFunctionPrefix);
		g_needsCtrl[i] = HasPrefix(*g_entries[i].keyText, kCtrlPrefix);
		g_needsShift[i] = HasPrefix(*g_entries[i].keyText, kShiftPrefix);
		g_padButton[i] = PadInput::GetButtonFromName(g_entries[i].padText->c_str());
	}

	g_functionButton = PadInput::GetButtonFromName(g_settings.padFunctionButton.c_str());

	g_slotActions[SaveSlotAction_Select] = { "Select slot", "SaveSlotSelectMod", &g_settings.saveSlotSelectMod };
	g_slotActions[SaveSlotAction_Save] = { "Save slot", "SaveSlotSaveMod", &g_settings.saveSlotSaveMod };
	g_slotActions[SaveSlotAction_Load] = { "Load slot", "SaveSlotLoadMod", &g_settings.saveSlotLoadMod };

	for (int i = 0; i < SaveSlotAction_Count; ++i)
		ParseModifierSpec(*g_slotActions[i].text, g_slotActionEnabled[i], g_slotActionMods[i]);

	const std::string* const slotKeyTexts[kSaveSlotCount] = {
		&g_settings.saveSlotKey1, &g_settings.saveSlotKey2, &g_settings.saveSlotKey3,
		&g_settings.saveSlotKey4, &g_settings.saveSlotKey5, &g_settings.saveSlotKey6,
		&g_settings.saveSlotKey7, &g_settings.saveSlotKey8, &g_settings.saveSlotKey9,
		&g_settings.saveSlotKey10,
	};

	for (int i = 0; i < kSaveSlotCount; ++i)
		g_saveSlotKey[i] = GetVirtualKeyFromName(*slotKeyTexts[i]);
}

const char* Hotkeys::GetLabel(Action action)
{
	return Valid(action) ? g_entries[action].label : "";
}

const char* Hotkeys::GetSettingKey(Action action)
{
	return Valid(action) ? g_entries[action].key : "";
}

int Hotkeys::GetKey(Action action)
{
	return Valid(action) ? *g_entries[action].value : 0;
}

bool Hotkeys::GetKeyNeedsFunction(Action action)
{
	return Valid(action) && g_needsFunction[action];
}

bool Hotkeys::GetKeyNeedsCtrl(Action action)
{
	return Valid(action) && g_needsCtrl[action];
}

bool Hotkeys::GetKeyNeedsShift(Action action)
{
	return Valid(action) && g_needsShift[action];
}

int Hotkeys::GetPadButton(Action action)
{
	return Valid(action) ? g_padButton[action] : PadInput::kNone;
}

void Hotkeys::SetKey(Action action, int key, bool needsFunction, bool needsCtrl, bool needsShift)
{
	if (!Valid(action))
		return;

	*g_entries[action].value = key;
	g_needsFunction[action] = key != 0 && needsFunction;
	g_needsCtrl[action] = key != 0 && needsCtrl && !IsCtrlKey(key);
	g_needsShift[action] = key != 0 && needsShift && !IsShiftKey(key);

	Settings::SaveString(kKeySection, g_entries[action].key,
		key != 0 ? KeyTextFor(key, g_needsFunction[action], g_needsCtrl[action], g_needsShift[action]).c_str() : "");
}

void Hotkeys::SetPadButton(Action action, int button)
{
	if (!Valid(action))
		return;

	g_padButton[action] = button;

	Settings::SaveString(kPadSection, g_entries[action].key, PadInput::GetButtonName(button));
}

int Hotkeys::GetFunctionKey()
{
	return g_modVals.functionKey;
}

void Hotkeys::SetFunctionKey(int key)
{
	g_modVals.functionKey = key;

	Settings::SaveString(kKeySection, "FunctionKey", key != 0 ? GetNameFromVirtualKey(key) : "");
}

int Hotkeys::GetFunctionButton()
{
	return g_functionButton;
}

void Hotkeys::SetFunctionButton(int button)
{
	g_functionButton = button;

	Settings::SaveString(kPadSection, "FunctionButton", PadInput::GetButtonName(button));
}

const char* Hotkeys::GetSaveSlotActionLabel(SaveSlotAction action)
{
	return ValidSlotAction(action) ? g_slotActions[action].label : "";
}

const char* Hotkeys::GetSaveSlotActionSettingKey(SaveSlotAction action)
{
	return ValidSlotAction(action) ? g_slotActions[action].settingKey : "";
}

bool Hotkeys::GetSaveSlotActionEnabled(SaveSlotAction action)
{
	return ValidSlotAction(action) && g_slotActionEnabled[action];
}

unsigned Hotkeys::GetSaveSlotActionMods(SaveSlotAction action)
{
	return ValidSlotAction(action) ? g_slotActionMods[action] : Mod_None;
}

void Hotkeys::SetSaveSlotAction(SaveSlotAction action, bool enabled, unsigned mods)
{
	if (!ValidSlotAction(action))
		return;

	g_slotActionEnabled[action] = enabled;
	g_slotActionMods[action] = mods & (Mod_Fn | Mod_Ctrl | Mod_Shift | Mod_Alt);

	const std::string spec = FormatModifierSpec(g_slotActionEnabled[action], g_slotActionMods[action]);
	Settings::SaveString(kKeySection, g_slotActions[action].settingKey, spec.c_str());
}

int Hotkeys::GetSaveSlotKey(int slot)
{
	return ValidSlot(slot) ? g_saveSlotKey[slot] : 0;
}

void Hotkeys::SetSaveSlotKey(int slot, int key)
{
	if (!ValidSlot(slot))
		return;

	g_saveSlotKey[slot] = key;
	Settings::SaveString(kKeySection, kSaveSlotKeyNames[slot], key != 0 ? GetNameFromVirtualKey(key) : "");
}

void Hotkeys::ApplySaveSlotPreset(SaveSlotPreset preset)
{
	for (int i = 0; i < kSaveSlotCount; ++i)
	{
		int key = 0;
		switch (preset)
		{
		case SaveSlotPreset_FKeys:
			key = VK_F1 + i;
			break;
		case SaveSlotPreset_Digits:
			key = i < 9 ? ('1' + i) : '0';
			break;
		case SaveSlotPreset_Numpad:
			key = i < 9 ? (VK_NUMPAD1 + i) : VK_NUMPAD0;
			break;
		case SaveSlotPreset_Clear:
		default:
			key = 0;
			break;
		}
		SetSaveSlotKey(i, key);
	}
}

void Hotkeys::FormatShortcut(int key, unsigned mods, char* out, size_t size)
{
	if (out == nullptr || size == 0)
		return;

	std::string text;
	if ((mods & Mod_Fn) != 0)
		text += "Fn+";
	if ((mods & Mod_Ctrl) != 0)
		text += "Ctrl+";
	if ((mods & Mod_Shift) != 0)
		text += "Shift+";
	if ((mods & Mod_Alt) != 0)
		text += "Alt+";

	text += key != 0 ? GetNameFromVirtualKey(key) : "[slot]";
	snprintf(out, size, "%s", text.c_str());
}

void Hotkeys::Poll()
{
	constexpr int kKeys = 256;

	bool polled[kKeys] = {};
	bool edge[kKeys] = {};

	auto pollKey = [&](int key) -> bool
	{
		if (key <= 0 || key >= kKeys)
			return false;

		if (!polled[key])
		{
			edge[key] = IsHotkeyPressed(key);
			polled[key] = true;
		}

		return edge[key];
	};

	for (int i = 0; i < Action_Count; ++i)
	{
		const int key = g_entries[i].value != nullptr ? *g_entries[i].value : 0;
		g_keyPressed[i] = pollKey(key);
	}

	for (int i = 0; i < kSaveSlotCount; ++i)
		g_saveSlotPressed[i] = pollKey(g_saveSlotKey[i]);
}

bool Hotkeys::Pressed(Action action)
{
	if (!Valid(action))
		return false;

	const bool key = g_keyPressed[action] && KeyGatePasses(action);

	if (key)
		return true;

	return PadInput::WasPressed(g_padButton[action]) && PadGatePasses();
}

bool Hotkeys::Repeating(Action action, unsigned delayMs, unsigned intervalMs)
{
	if (!Valid(action))
		return false;

	const bool key = IsHotkeyRepeating(*g_entries[action].value, delayMs, intervalMs)
		&& KeyGatePasses(action);

	if (key)
		return true;

	return PadInput::IsRepeating(g_padButton[action], delayMs, intervalMs) && PadGatePasses();
}

bool Hotkeys::SaveSlotActionPressed(SaveSlotAction action, int slot)
{
	if (!ValidSlotAction(action) || !ValidSlot(slot))
		return false;

	if (!g_slotActionEnabled[action] || g_saveSlotKey[slot] == 0 || !g_saveSlotPressed[slot])
		return false;

	const unsigned mods = g_slotActionMods[action];
	return ModifiersMatch(g_saveSlotKey[slot],
		(mods & Mod_Fn) != 0,
		(mods & Mod_Ctrl) != 0,
		(mods & Mod_Shift) != 0,
		(mods & Mod_Alt) != 0);
}
