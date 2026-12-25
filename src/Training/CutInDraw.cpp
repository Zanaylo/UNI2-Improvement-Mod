#include "Training/CutInDraw.h"

#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/OnlineState.h"
#include "Network/OnlineTrainingBattle.h"
#include "Hooks/GameHook.h"
#include "Training/CharacterDraw.h"

#include <cstdint>

namespace {

using BlackoutDraw_t = void(__cdecl*)();

constexpr char kSection[] = "Training";

GameHook<BlackoutDraw_t> g_blackoutDrawHook("CBtlCutInBlackOut::Draw");
GameHook<void*> g_blackoutAlphaHook("CBtlCutInBlackOut::GetBlackoutAlpha");
void* g_blackoutAlphaOriginal = nullptr;
bool g_hooksEnabled = true;
const char* g_status = "does not work in this game version";

bool TeamSelected(int team)
{
	if (team == 0)
		return g_modVals.hideExFlashPlayer1;

	if (team == 1)
		return g_modVals.hideExFlashPlayer2;

	return g_modVals.hideExFlashPlayer1 && g_modVals.hideExFlashPlayer2;
}

bool ActiveTeamHidden()
{
	if (g_modVals.hideExFlashPlayer1 && g_modVals.hideExFlashPlayer2)
		return true;

	if (!g_modVals.hideExFlashPlayer1 && !g_modVals.hideExFlashPlayer2)
		return false;

	const uintptr_t activeIndexAddr = RvaToAddress(GameOffsets::kBlackoutActiveIndex);
	const uintptr_t entriesBeginAddr = RvaToAddress(GameOffsets::kBlackoutEntriesBegin);

	if (activeIndexAddr == 0 || entriesBeginAddr == 0)
		return false;

	int32_t activeIndex = -1;
	if (TryReadMemory(&activeIndex, reinterpret_cast<const void*>(activeIndexAddr), sizeof(activeIndex)) &&
		activeIndex >= 0)
	{
		uint32_t begin = 0;
		int32_t team = -1;
		const uintptr_t entry = TryReadDword(reinterpret_cast<const void*>(entriesBeginAddr), begin) && begin != 0
			? static_cast<uintptr_t>(begin) + static_cast<uintptr_t>(activeIndex) * GameOffsets::kBlackoutEntryStride
			: 0;

		return entry != 0 &&
			TryReadMemory(&team, reinterpret_cast<const void*>(entry + GameOffsets::kBlackoutEntryTeam), sizeof(team)) &&
			TeamSelected(team);
	}

	const uintptr_t fadeSlotsBase = RvaToAddress(GameOffsets::kHudOverlaySlots);
	if (fadeSlotsBase == 0)
		return false;

	for (int i = 0; i < GameOffsets::kBlackoutFadeSlotCount; ++i)
	{
		uint32_t fade = 0;
		int32_t done = 1;
		int32_t team = -1;

		const uintptr_t slotAddr = fadeSlotsBase + static_cast<uintptr_t>(i) * sizeof(uint32_t);
		if (!TryReadDword(reinterpret_cast<const void*>(slotAddr), fade) || fade == 0)
			continue;

		if (!TryReadMemory(&done, reinterpret_cast<const void*>(fade + GameOffsets::kBlackoutEntryDone), sizeof(done)) ||
			done != 0)
		{
			continue;
		}

		if (TryReadMemory(&team, reinterpret_cast<const void*>(fade + GameOffsets::kBlackoutEntryTeam), sizeof(team)) &&
			TeamSelected(team))
		{
			return true;
		}
	}

	return false;
}

bool __cdecl ShouldHide()
{
	return CutInDraw::IsHidingActive() && ActiveTeamHidden();
}

void __cdecl HookedBlackoutDraw()
{
	if (ShouldHide())
		return;

	g_blackoutDrawHook.Original()();
}

// Game's LTCG helper returns blackout alpha in xmm0 and callers rely on edx surviving.
__declspec(naked) void HookedBlackoutAlpha()
{
	__asm
	{
		push ecx
		push edx
		call ShouldHide
		pop edx
		pop ecx
		test al, al
		jz call_original
		xorps xmm0, xmm0
		ret
	call_original:
		jmp dword ptr [g_blackoutAlphaOriginal]
	}
}

void SyncHooks()
{
	const bool want = g_modVals.hideExFlash;
	if (want == g_hooksEnabled)
		return;

	g_hooksEnabled = want;
	g_blackoutDrawHook.SetEnabled(want);
	g_blackoutAlphaHook.SetEnabled(want);
}

}

void CutInDraw::Install()
{
	if (!g_blackoutDrawHook.CreateRva(GameOffsets::kFnBlackoutDraw, &HookedBlackoutDraw))
	{
		LOG("CutInDraw: %s", g_status);
		return;
	}

	if (g_blackoutAlphaHook.CreateRva(GameOffsets::kFnBlackoutAlpha, &HookedBlackoutAlpha))
		g_blackoutAlphaOriginal = g_blackoutAlphaHook.Original();

	g_status = "";
	SyncHooks();
	CharacterDraw::SyncHook();
	LOG("CutInDraw: ready%s", g_blackoutAlphaHook.IsLive() ? " (with stage keep)" : "");
}

bool CutInDraw::IsAvailable()
{
	return g_blackoutDrawHook.IsLive();
}

bool CutInDraw::IsHidden()
{
	return g_modVals.hideExFlash;
}

bool CutInDraw::IsHidingActive()
{
	return g_modVals.hideExFlash && (!OnlineState::IsOnline() || OnlineTrainingBattle::IsActive());
}

void CutInDraw::SetHidden(bool hidden)
{
	g_modVals.hideExFlash = hidden;
	Settings::SaveInt(kSection, "HideExFlash", hidden ? 1 : 0);
	SyncHooks();
	CharacterDraw::SyncHook();
}

bool CutInDraw::PlayerHidden(int player)
{
	return player == 0 ? g_modVals.hideExFlashPlayer1 : g_modVals.hideExFlashPlayer2;
}

void CutInDraw::SetPlayerHidden(int player, bool hidden)
{
	if (player == 0)
	{
		g_modVals.hideExFlashPlayer1 = hidden;
		Settings::SaveInt(kSection, "HideExFlashPlayer1", hidden ? 1 : 0);
		return;
	}

	g_modVals.hideExFlashPlayer2 = hidden;
	Settings::SaveInt(kSection, "HideExFlashPlayer2", hidden ? 1 : 0);
}

bool CutInDraw::HidesPortrait(int team)
{
	return IsHidingActive() && TeamSelected(team);
}

const char* CutInDraw::StatusText()
{
	return g_status;
}
