#include "D3D9/Batch2D/RegisterSnapshot.h"

#include <cstring>

namespace Batch2D
{

bool ReadRegisters(const float* bank, uint32_t bankRegisters, uint32_t index, float* values, uint32_t count)
{
	const uint64_t end = static_cast<uint64_t>(index) * kRegisterFloats + count;
	if (end > static_cast<uint64_t>(bankRegisters) * kRegisterFloats)
		return false;

	memcpy(values, bank + index * kRegisterFloats, count * sizeof(float));
	return true;
}

bool RegisterSnapshot::Take(IDirect3DDevice9* device)
{
	m_taken = device != nullptr && SUCCEEDED(device->GetVertexShaderConstantF(0, m_vertex, kVertexRegisters)) &&
		SUCCEEDED(device->GetPixelShaderConstantF(0, m_pixel, kPixelRegisters));
	return m_taken;
}

bool RegisterSnapshot::Read(bool pixel, uint32_t index, float* values, uint32_t count) const
{
	if (!m_taken)
		return false;

	return pixel ? ReadRegisters(m_pixel, kPixelRegisters, index, values, count) :
		ReadRegisters(m_vertex, kVertexRegisters, index, values, count);
}

}
