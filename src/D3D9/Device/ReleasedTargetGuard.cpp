#include "D3D9/Device/ReleasedTargetGuard.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <atomic>
#include <cstdint>

namespace {

using BindQueuedTargetFn = int(__cdecl*)(int unused, void* command);

constexpr int kCommandDone = 1;

GameHook<BindQueuedTargetFn> g_bindHook("BindQueuedTarget");
std::atomic<bool> g_reported{ false };

bool TargetIsGone(const void* command)
{
	uint32_t holder = 0;
	uint32_t texture = 0;

	return command != nullptr &&
		TryReadDword(static_cast<const uint8_t*>(command) + GameOffsets::kQueuedTargetHolder, holder) && holder != 0 &&
		(!TryReadDword(reinterpret_cast<const void*>(holder), texture) || texture == 0);
}

// While closing, the game flushes its draw queue after releasing the render targets and read a null texture here
// (crash of 2026-12-25, uni2.exe+0x47f5e1).
int __cdecl HookedBindQueuedTarget(int unused, void* command)
{
	if (!TargetIsGone(command))
		return g_bindHook.Original()(unused, command);

	if (!g_reported.exchange(true))
		LOG("ReleasedTargetGuard: a queued draw pointed at a released render target and was skipped");

	return kCommandDone;
}

}

void ReleasedTargetGuard::Install()
{
	if (!g_bindHook.InstallRva(GameOffsets::kFnBindQueuedTarget, &HookedBindQueuedTarget))
		LOG("ReleasedTargetGuard: the queued target callback is not where this game version expects it");
}
