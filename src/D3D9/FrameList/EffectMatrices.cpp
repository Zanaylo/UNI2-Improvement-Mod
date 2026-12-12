#include "D3D9/FrameList/EffectMatrices.h"

#include "Core/CodeFingerprint.h"
#include "Core/MeasuredCode.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <cstdio>
#include <cstring>

namespace {

const CodeFingerprint kSetMatrixCode[] = {
	{ GameOffsets::kFnSetEffectMatrixParam, { 0x55, 0x8B, 0xEC, 0xA1 }, 4, GameOffsets::kEffectParamCursor,
		{ 0x56, 0x57, 0xFF, 0x75, 0x08, 0x8B, 0xF9 }, 7 },
};

using SetMatrixFn = void(__fastcall*)(void* effect, void* unused, const char* name, const float* matrix, uint32_t extra);

GameHook<SetMatrixFn> g_setMatrixHook("Effect set matrix");

struct Matrix
{
	float values[EffectMatrices::kFloats];
	bool seen;
};

Matrix g_world = {};
Matrix g_view = {};
Matrix g_projection = {};
bool g_installed = false;

Matrix* Named(const char* name)
{
	if (strcmp(name, "g_mWorld") == 0)
		return &g_world;

	if (strcmp(name, "g_mView") == 0)
		return &g_view;

	return strcmp(name, "g_mProj") == 0 ? &g_projection : nullptr;
}

void Remember(Matrix& matrix, const float* values)
{
	memcpy(matrix.values, values, sizeof(matrix.values));
	matrix.seen = true;
}

void __fastcall HookedSetMatrix(void* effect, void* unused, const char* name, const float* matrix, uint32_t extra)
{
	Matrix* const target = name == nullptr || matrix == nullptr ? nullptr : Named(name);

	if (target != nullptr)
		Remember(*target, matrix);

	g_setMatrixHook.Original()(effect, unused, name, matrix, extra);
}

const float* ValuesOf(const Matrix& matrix)
{
	return matrix.seen ? matrix.values : nullptr;
}

}

bool EffectMatrices::Install(char* status, size_t capacity)
{
	if (g_installed)
		return true;

	if (MeasuredCode::FirstMismatch(kSetMatrixCode) != MeasuredCode::kAllMatch)
	{
		sprintf_s(status, capacity, "rva 0x%x is not the measured 1.43 code",
			static_cast<unsigned>(GameOffsets::kFnSetEffectMatrixParam));
		return false;
	}

	if (!g_setMatrixHook.CreateRva(GameOffsets::kFnSetEffectMatrixParam, &HookedSetMatrix))
	{
		sprintf_s(status, capacity, "the effect matrix hook failed");
		return false;
	}

	g_installed = true;
	return true;
}

void EffectMatrices::SetEnabled(bool enabled)
{
	g_setMatrixHook.SetEnabled(enabled);
}

void EffectMatrices::Forget()
{
	g_world = {};
	g_view = {};
	g_projection = {};
}

const float* EffectMatrices::World()
{
	return ValuesOf(g_world);
}

const float* EffectMatrices::View()
{
	return ValuesOf(g_view);
}

const float* EffectMatrices::Projection()
{
	return ValuesOf(g_projection);
}
