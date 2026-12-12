#include "D3D9/FrameReplay/MatrixSites.h"

#include <cstring>

namespace FrameReplay {

namespace {

constexpr int kTranslationX = 3;
constexpr int kTranslationY = 7;
constexpr int kTranslationZ = 11;

}

// The copy sits in the upload heap, which is write-combined: searching it for every draw took 8 ms a tick.
float* FindTransposed(const uint8_t* source, uint8_t* copy, size_t bytes, const float* transposed)
{
	constexpr size_t kRegisterBytes = 4 * sizeof(float);
	constexpr size_t kMatrixBytes = 16 * sizeof(float);
	for (size_t at = 0; at + kMatrixBytes <= bytes; at += kRegisterBytes)
	{
		if (memcmp(source + at, transposed, kMatrixBytes) == 0)
			return reinterpret_cast<float*>(copy + at);
	}

	return nullptr;
}

void MatrixSites::Add(float* transposed, const FrameList::WorldStep& step)
{
	m_sites.push_back({ transposed, { transposed[kTranslationX], transposed[kTranslationY], transposed[kTranslationZ] }, step });
	m_moving += step.x != 0.0f || step.y != 0.0f || step.z != 0.0f ? 1 : 0;
}

void MatrixSites::Place(float ahead) const
{
	for (const Site& site : m_sites)
	{
		site.transposed[kTranslationX] = site.origin[0] + site.step.x * ahead;
		site.transposed[kTranslationY] = site.origin[1] + site.step.y * ahead;
		site.transposed[kTranslationZ] = site.origin[2] + site.step.z * ahead;
	}
}

void MatrixSites::Clear()
{
	m_sites.clear();
	m_moving = 0;
}

}
