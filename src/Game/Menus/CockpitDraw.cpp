#include "Game/Menus/CockpitDraw.h"

#include "Core/Config/interfaces.h"
#include "Core/Harness/CleanFrame.h"
#include "Core/logger.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

namespace {

typedef void(__cdecl* DrawFn)();

GameHook<DrawFn> g_drawHook("BattleCockpitDraw");
CockpitDraw::IDrawer* g_drawer = nullptr;

void __cdecl HookedDraw()
{
	g_drawHook.Original()();

	if (!CleanFrame::IsOn() && !g_modVals.streamerMode)
		g_drawer->Draw();
}

}

bool CockpitDraw::Install(IDrawer* drawer)
{
	if (drawer == nullptr)
		return false;

	g_drawer = drawer;

	if (g_drawHook.InstallRva(GameOffsets::kFnBattleCockpitDraw, &HookedDraw))
		return true;

	LOG("CockpitDraw: the battle HUD is not where this game version expects it");
	return false;
}
