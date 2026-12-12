#pragma once

#include "D3D9/Batch2D/EffectDraw.h"

#include <d3d12.h>

#include <cstdint>

namespace Batch2D
{
	struct EffectPipelineKey
	{
		static constexpr int kValues = 41;

		const EffectProgram* program;
		uint32_t values[kValues];
	};

	EffectPipelineKey EffectPipelineKeyOf(const EffectDraw& draw, const D3D12_RESOURCE_DESC& target);
	bool SamePipeline(const EffectPipelineKey& a, const EffectPipelineKey& b);
}
