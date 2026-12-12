#include "D3D9/Batch2D/EffectCalls.h"

#include "Core/utils.h"

#include <cstring>

namespace {

struct TechniqueDesc
{
	const char* name;
	UINT passes;
	UINT annotations;
};

using GetTechniqueDescFn = HRESULT(__stdcall*)(const void* effect, const void* handle, TechniqueDesc* desc);
using GetParameterByNameFn = const void*(__stdcall*)(const void* effect, const void* parent, const char* name);
using GetFloatArrayFn = HRESULT(__stdcall*)(const void* effect, const void* parameter, float* values, UINT count);
using GetMatrixFn = HRESULT(__stdcall*)(const void* effect, const void* parameter, float* values);
using GetCurrentTechniqueFn = const void*(__stdcall*)(const void* effect);
using GetTextureFn = HRESULT(__stdcall*)(const void* effect, const void* parameter, IDirect3DBaseTexture9** texture);

constexpr int kGetTechniqueDescSlot = 5;
constexpr int kGetParameterByNameSlot = 9;
constexpr int kGetFloatArraySlot = 33;
constexpr int kGetMatrixTransposeSlot = 45;
constexpr int kGetTextureSlot = 53;
constexpr int kGetCurrentTechniqueSlot = 59;

template <typename Fn>
Fn Slot(const void* effect, int slot)
{
	const auto vtable = *static_cast<const uintptr_t* const*>(effect);
	return reinterpret_cast<Fn>(vtable[slot]);
}

}

void* EffectCalls::Method(const void* effect, int slot)
{
	return Slot<void*>(effect, slot);
}

const void* EffectCalls::CurrentTechnique(const void* effect)
{
	return Slot<GetCurrentTechniqueFn>(effect, kGetCurrentTechniqueSlot)(effect);
}

bool EffectCalls::TechniqueName(const void* effect, const void* technique, char* name, size_t capacity)
{
	TechniqueDesc desc = {};
	if (FAILED(Slot<GetTechniqueDescFn>(effect, kGetTechniqueDescSlot)(effect, technique, &desc)) || desc.name == nullptr)
		return false;

	memset(name, 0, capacity);
	return TryReadMemory(name, desc.name, capacity - 1);
}

const void* EffectCalls::Parameter(const void* effect, const char* name)
{
	return Slot<GetParameterByNameFn>(effect, kGetParameterByNameSlot)(effect, nullptr, name);
}

bool EffectCalls::Floats(const void* effect, const void* parameter, float* values, uint32_t count)
{
	return SUCCEEDED(Slot<GetFloatArrayFn>(effect, kGetFloatArraySlot)(effect, parameter, values, count));
}

bool EffectCalls::TransposedMatrix(const void* effect, const void* parameter, float* values)
{
	return SUCCEEDED(Slot<GetMatrixFn>(effect, kGetMatrixTransposeSlot)(effect, parameter, values));
}

IDirect3DBaseTexture9* EffectCalls::Texture(const void* effect, const void* parameter)
{
	IDirect3DBaseTexture9* texture = nullptr;
	return SUCCEEDED(Slot<GetTextureFn>(effect, kGetTextureSlot)(effect, parameter, &texture)) ? texture : nullptr;
}

bool EffectCalls::EffectParameters::Floats(const char* name, float* values, uint32_t count)
{
	const void* parameter = Parameter(m_effect, name);
	return parameter != nullptr && EffectCalls::Floats(m_effect, parameter, values, count);
}

bool EffectCalls::EffectParameters::Matrix(const char* name, float* values)
{
	const void* parameter = Parameter(m_effect, name);
	return parameter != nullptr && TransposedMatrix(m_effect, parameter, values);
}
