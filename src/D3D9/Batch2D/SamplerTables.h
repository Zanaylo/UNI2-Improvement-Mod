#pragma once

#include "D3D9/Batch2D/EffectProgram.h"

#include <d3d12.h>

#include <array>
#include <vector>

namespace Batch2D
{
	class SamplerTables
	{
	public:
		static constexpr int kSlots = EffectProgram::kMostSlots;
		static constexpr int kMostTables = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE / kSlots;
		static constexpr int kFull = -1;

		using Table = std::array<D3D12_SAMPLER_DESC, kSlots>;

		int Find(const D3D12_SAMPLER_DESC (&samplers)[kSlots], bool& added);
		int Count() const { return static_cast<int>(m_tables.size()); }
		void Reset() { m_tables.clear(); }

	private:
		std::vector<Table> m_tables;
	};
}
