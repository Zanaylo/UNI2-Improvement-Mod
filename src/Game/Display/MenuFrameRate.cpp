#include "Game/Display/MenuFrameRate.h"

#include "Core/Boot/Compat.h"
#include "Core/CodeFingerprint.h"
#include "Core/Config/interfaces.h"
#include "Core/MeasuredCode.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Replays/ReplayState.h"
#include "Hooks/GameHook.h"
#include "Network/NetLink.h"

#include <Windows.h>

#include <cstdint>
#include <cstdio>

namespace {

constexpr size_t kPaniSpeedOffset = 0x30;
constexpr float kHalfStepScale = 0.5f;

constexpr int kMenuInputSlotCount = 4;
constexpr size_t kMenuInputSlotStride = 0x9c;
constexpr size_t kMenuInputHoldOffset = 0x30;
constexpr size_t kMenuInputRepeatOffset = 0x34;

const CodeFingerprint kMenuFrameCode[] = {
	{ GameOffsets::kSitePaniFrameStepPeriod, { 0xF3, 0x0F, 0x59, 0x0D }, 4,
		GameOffsets::kFramePeriodSeconds, { 0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x24 }, 6 },
	{ GameOffsets::kSiteMenuInputHoldInc,
		{ 0xFF, 0x40, 0xD8, 0x8D, 0x48, 0xE4, 0xFF, 0x40, 0xDC }, 9, 0, {}, 0 },
};

using StepFn = void(__fastcall*)(void*, void*);

GameHook<StepFn> g_paniStepHook("PaniFrameStep");
GameHook<StepFn> g_menuInputStepHook("MenuInputStep");

bool g_installed = false;
volatile LONG g_active120 = 0;
volatile LONG g_oddFrame = 0;
uint32_t g_lastScene = 0;
char g_status[160] = "off";

void __fastcall HookedPaniFrameStep(void* self, void* unused)
{
	if (self == nullptr || InterlockedCompareExchange(&g_active120, 0, 0) == 0)
	{
		g_paniStepHook.Original()(self, unused);
		return;
	}

	float* const speedField = reinterpret_cast<float*>(static_cast<uint8_t*>(self) + kPaniSpeedOffset);
	const float originalSpeed = *speedField;
	const float scaledSpeed = originalSpeed * kHalfStepScale;

	*speedField = scaledSpeed;
	g_paniStepHook.Original()(self, unused);

	if (*speedField == scaledSpeed)
		*speedField = originalSpeed;
}

void __fastcall HookedMenuInputStep(void* self, void* unused)
{
	if (self != nullptr &&
		InterlockedCompareExchange(&g_active120, 0, 0) != 0 &&
		InterlockedCompareExchange(&g_oddFrame, 0, 0) != 0)
	{
		uint8_t* const base = static_cast<uint8_t*>(self);

		for (int i = 0; i < kMenuInputSlotCount; ++i)
		{
			uint8_t* const slot = base + static_cast<size_t>(i) * kMenuInputSlotStride;
			int32_t* const hold = reinterpret_cast<int32_t*>(slot + kMenuInputHoldOffset);
			int32_t* const repeat = reinterpret_cast<int32_t*>(slot + kMenuInputRepeatOffset);

			if (*hold > 0 && *repeat > 0)
			{
				--(*hold);
				--(*repeat);
			}
		}
	}

	g_menuInputStepHook.Original()(self, unused);
}

bool IsMenuSceneAllowed(uint32_t& outScene)
{
	outScene = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kSceneId)), outScene))
		return false;

	if (outScene == 0 ||
		outScene == GameOffsets::kSceneBattle ||
		outScene == GameOffsets::kSceneBoot ||
		outScene == GameOffsets::kSceneNetwork)
	{
		return false;
	}

	uint32_t requestFlag = 0;
	uint32_t requestedScene = 0;
	if (TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kSceneRequestFlag)), requestFlag) &&
		requestFlag != 0 &&
		TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kSceneRequest)), requestedScene))
	{
		if (requestedScene == GameOffsets::kSceneBattle || requestedScene == GameOffsets::kSceneNetwork)
			return false;
	}

	if (GameState::IsInMatch() || GameState::IsSimulating() || ReplayState::IsPlaying())
		return false;

	if (OnlineState::IsOnline() || GameState::IsNetworkSelection())
		return false;

	const NetLink::Snapshot& link = NetLink::Current();
	if (link.lobby != 0 || link.backend != NetLink::Backend_None)
		return false;

	return true;
}

void SetActive(bool active, uint32_t scene)
{
	const bool wasActive = InterlockedCompareExchange(&g_active120, 0, 0) != 0;
	if (active == wasActive)
	{
		g_lastScene = scene;
		return;
	}

	g_lastScene = scene;
	InterlockedExchange(&g_oddFrame, 0);
	InterlockedExchange(&g_active120, active ? 1 : 0);

	g_paniStepHook.SetEnabled(active);
	g_menuInputStepHook.SetEnabled(active);

	LOG("MenuFrameRate: %s (scene %u)", active ? "120 fps active" : "60 fps locked", scene);
}

bool Refuse(const char* why)
{
	strncpy_s(g_status, why, _TRUNCATE);
	LOG("MenuFrameRate: %s", g_status);
	return false;
}

}

bool MenuFrameRate::Install()
{
	if (g_installed)
		return true;

	if (Compat::SafeMode())
		return Refuse("off in safe mode");

	const int mismatch = MeasuredCode::FirstMismatch(kMenuFrameCode);
	if (mismatch != MeasuredCode::kAllMatch)
		return Refuse("game code does not match measured build");

	if (!g_paniStepHook.InstallRva(GameOffsets::kFnPaniFrameStep, &HookedPaniFrameStep) ||
		!g_menuInputStepHook.InstallRva(GameOffsets::kFnMenuInputStep, &HookedMenuInputStep))
	{
		g_paniStepHook.SetEnabled(false);
		g_menuInputStepHook.SetEnabled(false);
		return Refuse("could not hook menu animation or input step");
	}

	g_paniStepHook.SetEnabled(false);
	g_menuInputStepHook.SetEnabled(false);
	g_installed = true;
	strncpy_s(g_status, "off", _TRUNCATE);
	LOG("MenuFrameRate: ready (parked until enabled in menus)");
	return true;
}

void MenuFrameRate::OnFrame()
{
	if (!g_installed)
		return;

	if (!g_modVals.menu120Fps || Compat::SafeMode())
	{
		SetActive(false, 0);
		return;
	}

	uint32_t scene = 0;
	const bool allow120 = IsMenuSceneAllowed(scene);
	SetActive(allow120, scene);

	if (allow120)
	{
		const LONG nextParity = InterlockedCompareExchange(&g_oddFrame, 0, 0) == 0 ? 1 : 0;
		InterlockedExchange(&g_oddFrame, nextParity);
	}
}

bool MenuFrameRate::IsActive120()
{
	return g_installed && InterlockedCompareExchange(&g_active120, 0, 0) != 0;
}

const char* MenuFrameRate::StatusText()
{
	if (!g_installed)
		return g_status;

	if (!g_modVals.menu120Fps)
		return "off";

	if (IsActive120())
	{
		sprintf_s(g_status, "120 fps active (menu scene %u)", g_lastScene);
		return g_status;
	}

	sprintf_s(g_status, "60 fps locked (match / online, scene %u)", g_lastScene);
	return g_status;
}
