#pragma once

#include "D3D9/FrameList/WorldTags.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace FrameReplay
{
	float* FindTransposed(const uint8_t* source, uint8_t* copy, size_t bytes, const float* transposed);

	class MatrixSites
	{
	public:
		void Add(float* transposed, const FrameList::WorldStep& step);
		void Place(float ahead) const;
		int Count() const { return static_cast<int>(m_sites.size()); }
		int Moving() const { return m_moving; }
		void Clear();

	private:
		struct Site
		{
			float* transposed;
			float origin[3];
			FrameList::WorldStep step;
		};

		std::vector<Site> m_sites;
		int m_moving = 0;
	};
}
