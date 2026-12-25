#include "Training/CharacterDraw.h"

#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/OnlineState.h"
#include "Network/OnlineTrainingBattle.h"
#include "Hooks/GameHook.h"
#include "Training/CutInDraw.h"

#include <Windows.h>

#include <cstdint>

namespace {

using ObjectType_t = int(__fastcall*)(void*, void*);

enum ObjectDrawAction : int
{
	Action_SkipAll = 0,
	Action_SimOnly = 1,
	Action_Normal = 2,
};

constexpr char kSection[] = "Training";

GameHook<void*> g_objectDrawHook("ObjectDraw");
void* g_objectDrawOriginal = nullptr;
bool g_hookEnabled = true;
const char* g_status = "does not work in this game version";

int TypeOf(void* object)
{
	void** vtable = nullptr;
	if (!TryReadMemory(&vtable, object, sizeof(vtable)) || vtable == nullptr)
		return -1;

	void* fn = nullptr;
	if (!TryReadMemory(&fn, vtable + GameOffsets::kObjectTypeVTableSlot, sizeof(fn)) || fn == nullptr)
		return -1;

	return reinterpret_cast<ObjectType_t>(fn)(object, nullptr);
}

bool IsCutInPortrait(void* object)
{
	uint32_t flags = 0;
	const void* const at = static_cast<const uint8_t*>(object) + GameOffsets::kCharaObjectFlags;

	return TryReadDword(at, flags) && (flags & GameOffsets::kCutInPortraitMask) == GameOffsets::kCutInPortraitMask;
}

int TeamOf(void* object)
{
	uint8_t team = 0;
	const void* const at = static_cast<const uint8_t*>(object) + GameOffsets::kCharaSideIndex;

	if (!TryReadMemory(&team, at, sizeof(team)))
		return -1;

	return static_cast<int>(team);
}

bool TeamMatches(int team, bool p1, bool p2)
{
	if (team == 0)
		return p1;

	if (team == 1)
		return p2;

	return p1 && p2;
}

bool ShouldHideObject(void* object)
{
	if (!g_modVals.hideCharacters && !g_modVals.hidePlayerEffects && !g_modVals.hideExFlash)
		return false;

	if (OnlineState::IsOnline() && !OnlineTrainingBattle::IsActive())
		return false;

	const int team = TeamOf(object);

	if (g_modVals.hideExFlash && IsCutInPortrait(object) && CutInDraw::HidesPortrait(team))
		return true;

	if (!g_modVals.hideCharacters && !g_modVals.hidePlayerEffects)
		return false;

	const int type = TypeOf(object);

	if (type == GameOffsets::kObjectTypeCharacter)
		return g_modVals.hideCharacters && TeamMatches(team, g_modVals.hidePlayer1, g_modVals.hidePlayer2);

	if (type == GameOffsets::kObjectTypeEffect)
	{
		return g_modVals.hidePlayerEffects &&
			TeamMatches(team, g_modVals.hideEffectsPlayer1, g_modVals.hideEffectsPlayer2);
	}

	return false;
}

int __cdecl DecideObjectDraw(int sim, int draw, void* object)
{
	if (object == nullptr)
		return Action_Normal;

	if (sim != 0 && draw == 0)
		return Action_Normal;

	if (!ShouldHideObject(object))
		return Action_Normal;

	// ObjectDraw only skips drawing on draw == 0 when sim != 0; while paused (sim == 0) no
	// simulation runs inside it, so returning 1 directly keeps the object hidden during freeze.
	return sim != 0 ? Action_SimOnly : Action_SkipAll;
}

// LTCG convention at 0x1ce3c0: cl = sim, dl = draw, [esp+4] = Object* (caller cleans 4 bytes), returns 1.
__declspec(naked) void HookedObjectDraw()
{
	__asm
	{
		push ecx
		push edx
		push dword ptr [esp + 12]
		movzx eax, dl
		push eax
		movzx eax, cl
		push eax
		call DecideObjectDraw
		add esp, 12
		pop edx
		pop ecx
		cmp eax, 2
		je call_original
		test eax, eax
		jz skip_all
		xor edx, edx
	call_original:
		jmp dword ptr [g_objectDrawOriginal]
	skip_all:
		mov eax, 1
		ret
	}
}

bool NeedsHook()
{
	return g_modVals.hideCharacters || g_modVals.hidePlayerEffects || g_modVals.hideExFlash;
}

}

void CharacterDraw::Install()
{
	if (!g_objectDrawHook.CreateRva(GameOffsets::kFnObjectDraw, &HookedObjectDraw))
	{
		LOG("CharacterDraw: %s", g_status);
		return;
	}

	g_objectDrawOriginal = g_objectDrawHook.Original();
	g_status = "";
	SyncHook();
	LOG("CharacterDraw: ready");
}

void CharacterDraw::SyncHook()
{
	if (!g_objectDrawHook.IsLive())
		return;

	const bool want = NeedsHook();
	if (want == g_hookEnabled)
		return;

	g_hookEnabled = want;
	g_objectDrawHook.SetEnabled(want);
}

bool CharacterDraw::IsAvailable()
{
	return g_objectDrawHook.IsLive();
}

bool CharacterDraw::IsHidden()
{
	return g_modVals.hideCharacters;
}

void CharacterDraw::SetHidden(bool hidden)
{
	g_modVals.hideCharacters = hidden;
	Settings::SaveInt(kSection, "HideCharacters", hidden ? 1 : 0);
	SyncHook();
}

void CharacterDraw::Toggle()
{
	SetHidden(!IsHidden());
}

bool CharacterDraw::PlayerHidden(int player)
{
	return player == 0 ? g_modVals.hidePlayer1 : g_modVals.hidePlayer2;
}

void CharacterDraw::SetPlayerHidden(int player, bool hidden)
{
	if (player == 0)
	{
		g_modVals.hidePlayer1 = hidden;
		Settings::SaveInt(kSection, "HidePlayer1", hidden ? 1 : 0);
		return;
	}

	g_modVals.hidePlayer2 = hidden;
	Settings::SaveInt(kSection, "HidePlayer2", hidden ? 1 : 0);
}

bool CharacterDraw::EffectsHidden()
{
	return g_modVals.hidePlayerEffects;
}

void CharacterDraw::SetEffectsHidden(bool hidden)
{
	g_modVals.hidePlayerEffects = hidden;
	Settings::SaveInt(kSection, "HidePlayerEffects", hidden ? 1 : 0);
	SyncHook();
}

bool CharacterDraw::EffectsPlayerHidden(int player)
{
	return player == 0 ? g_modVals.hideEffectsPlayer1 : g_modVals.hideEffectsPlayer2;
}

void CharacterDraw::SetEffectsPlayerHidden(int player, bool hidden)
{
	if (player == 0)
	{
		g_modVals.hideEffectsPlayer1 = hidden;
		Settings::SaveInt(kSection, "HideEffectsPlayer1", hidden ? 1 : 0);
		return;
	}

	g_modVals.hideEffectsPlayer2 = hidden;
	Settings::SaveInt(kSection, "HideEffectsPlayer2", hidden ? 1 : 0);
}

const char* CharacterDraw::StatusText()
{
	return g_status;
}
