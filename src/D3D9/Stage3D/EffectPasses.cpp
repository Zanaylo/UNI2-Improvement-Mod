#include "D3D9/Stage3D/EffectPasses.h"

#include "D3D9/Batch2D/EffectCalls.h"
#include "D3D9/Batch2D/EffectSources.h"
#include "Hooks/GameHook.h"

#include <Windows.h>

#include <cstdio>

namespace {

using BeginPassFn = HRESULT(__stdcall*)(void* effect, UINT pass);
using EndPassFn = HRESULT(__stdcall*)(void* effect);

GameHook<BeginPassFn> g_beginPassHook("ID3DXEffect::BeginPass");
GameHook<EndPassFn> g_endPassHook("ID3DXEffect::EndPass");
EffectPasses::Pass g_current = {};
bool g_installed = false;
int g_watchers = 0;

HRESULT __stdcall HookedBeginPass(void* effect, UINT pass)
{
	const HRESULT result = g_beginPassHook.Original()(effect, pass);
	if (SUCCEEDED(result))
		g_current = { effect, EffectCalls::CurrentTechnique(effect), static_cast<uint32_t>(pass) };

	return result;
}

HRESULT __stdcall HookedEndPass(void* effect)
{
	g_current = {};
	return g_endPassHook.Original()(effect);
}

}

bool EffectPasses::Install(char* status, size_t capacity)
{
	if (g_installed)
		return true;

	const void* effect = EffectSources::First();
	if (effect == nullptr)
	{
		sprintf_s(status, capacity, "no effect has been created yet");
		return false;
	}

	if (!g_beginPassHook.Create(EffectCalls::Method(effect, EffectCalls::kBeginPassSlot), &HookedBeginPass) ||
		!g_endPassHook.Create(EffectCalls::Method(effect, EffectCalls::kEndPassSlot), &HookedEndPass))
	{
		sprintf_s(status, capacity, "the effect pass hooks failed");
		return false;
	}

	g_installed = true;
	return true;
}

void EffectPasses::Watch(bool on)
{
	g_watchers += on ? 1 : -1;
	g_watchers = g_watchers < 0 ? 0 : g_watchers;
	g_current = {};
	g_beginPassHook.SetEnabled(g_watchers > 0);
	g_endPassHook.SetEnabled(g_watchers > 0);
}

EffectPasses::Pass EffectPasses::Current()
{
	return g_current;
}
