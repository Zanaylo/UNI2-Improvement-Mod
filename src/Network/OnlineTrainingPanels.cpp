#include "Network/OnlineTrainingPanels.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"
#include "Network/OnlineTrainingBattle.h"
#include "Network/OnlineTrainingPanelClock.h"

#include <cstdint>

namespace {

using UpdatePanelsFn = void(__fastcall*)(uint8_t simulating, void* unused);

constexpr uint8_t kSimulating = 1;

GameHook<UpdatePanelsFn> g_updateHook("TrainingPanelsUpdate");
OnlineTrainingPanelClock g_clock;

void ShowWithoutCounting(void* unused)
{
	uint32_t* const roundPhase = reinterpret_cast<uint32_t*>(RvaToAddress(GameOffsets::kRoundPhase));
	const uint32_t saved = *roundPhase;

	*roundPhase = GameOffsets::kRoundPhaseBeforeFight;
	g_updateHook.Original()(kSimulating, unused);
	*roundPhase = saved;
}

// The game shows the Damage info and Frame info boxes only when the pass that draws also simulates (cl = 1).
// A netplay battle simulates and draws in separate passes, so cl is always 0 there and the boxes stay hidden.
void __fastcall HookedUpdatePanels(uint8_t simulating, void* unused)
{
	if (!OnlineTrainingBattle::IsActive())
	{
		g_updateHook.Original()(simulating, unused);
		return;
	}

	const int32_t frame = *reinterpret_cast<const int32_t*>(RvaToAddress(GameOffsets::kRollbackSpareWord));
	if (!g_clock.Advance(frame))
	{
		ShowWithoutCounting(unused);
		return;
	}

	g_updateHook.Original()(kSimulating, unused);
}

}

bool OnlineTrainingPanels::Install()
{
	const bool hooked = g_updateHook.InstallRva(GameOffsets::kFnTrainingPanelsUpdate, &HookedUpdatePanels);
	LOG("OnlineTrainingPanels: %s", hooked ? "hooked" : "the training panels are not where this game version expects them");
	return hooked;
}
