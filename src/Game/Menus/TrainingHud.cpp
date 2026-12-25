#include "Game/Menus/TrainingHud.h"

#include "Core/Config/interfaces.h"
#include "Core/Harness/CleanFrame.h"
#include "Core/logger.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <cstdio>

namespace {

typedef void(__fastcall* DrawFn)(void* self, void* unused);

GameHook<DrawFn> g_drawHook("TrainingDamageInfoDraw");
GameHook<DrawFn> g_takeoverDrawHook("ReplayAssistDraw");
TrainingHud::IDrawer* g_drawer = nullptr;

char g_status[128] = "the training HUD is not where this game version expects it";

void DrawOurs()
{
	if (CleanFrame::IsOn() || g_modVals.streamerMode)
		return;

	g_drawer->Draw(GameOffsets::kTrainingInfoLayer);
}

void __fastcall HookedDraw(void* self, void* unused)
{
	g_drawHook.Original()(self, unused);
	DrawOurs();
}

void __fastcall HookedTakeoverDraw(void* self, void* unused)
{
	g_takeoverDrawHook.Original()(self, unused);
	DrawOurs();
}

}

bool TrainingHud::Install(IDrawer* drawer)
{
	if (drawer == nullptr)
		return false;

	g_drawer = drawer;

	if (!g_drawHook.InstallRva(GameOffsets::kFnTrainingDamageInfoDraw, &HookedDraw))
	{
		LOG("TrainingHud: %s", g_status);
		return false;
	}

	if (!g_takeoverDrawHook.InstallRva(GameOffsets::kFnReplayAssistDraw, &HookedTakeoverDraw))
		LOG("TrainingHud: not drawn in the replay takeover");

	sprintf_s(g_status, "hooked");
	LOG("TrainingHud: hooked");
	return true;
}

const char* TrainingHud::StatusText()
{
	return g_status;
}
