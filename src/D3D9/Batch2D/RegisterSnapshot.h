#pragma once

#include <d3d9.h>

#include <cstdint>

namespace Batch2D
{
	constexpr uint32_t kRegisterFloats = 4;
	constexpr uint32_t kVertexRegisters = 256;
	constexpr uint32_t kPixelRegisters = 224;

	bool ReadRegisters(const float* bank, uint32_t bankRegisters, uint32_t index, float* values, uint32_t count);

	class RegisterSnapshot
	{
	public:
		bool Take(IDirect3DDevice9* device);
		void Clear() { m_taken = false; }
		bool Taken() const { return m_taken; }
		bool Read(bool pixel, uint32_t index, float* values, uint32_t count) const;

	private:
		float m_vertex[kVertexRegisters * kRegisterFloats] = {};
		float m_pixel[kPixelRegisters * kRegisterFloats] = {};
		bool m_taken = false;
	};
}
