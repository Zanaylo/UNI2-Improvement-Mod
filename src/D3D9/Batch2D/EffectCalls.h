#pragma once

#include "D3D9/Batch2D/ConstantPacking.h"

#include <d3d9.h>

#include <cstddef>
#include <cstdint>

namespace EffectCalls
{
	constexpr int kBeginPassSlot = 64;
	constexpr int kEndPassSlot = 66;

	void* Method(const void* effect, int slot);
	const void* CurrentTechnique(const void* effect);
	bool TechniqueName(const void* effect, const void* technique, char* name, size_t capacity);
	const void* Parameter(const void* effect, const char* name);
	bool Floats(const void* effect, const void* parameter, float* values, uint32_t count);
	bool TransposedMatrix(const void* effect, const void* parameter, float* values);
	IDirect3DBaseTexture9* Texture(const void* effect, const void* parameter);

	class EffectParameters : public Batch2D::IParameterSource
	{
	public:
		explicit EffectParameters(const void* effect) : m_effect(effect) {}

		bool Floats(const char* name, float* values, uint32_t count) override;
		bool Matrix(const char* name, float* values) override;

	private:
		const void* m_effect;
	};
}
