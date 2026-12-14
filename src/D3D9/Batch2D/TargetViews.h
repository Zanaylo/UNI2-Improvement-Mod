#pragma once

#include <d3d12.h>

namespace Batch2D
{
	constexpr UINT kMostViewTargets = 4;

	struct TargetViews
	{
		ID3D12Resource* targets[kMostViewTargets];
		UINT targetCount;
		ID3D12Resource* depth;
		DXGI_FORMAT depthFormat;
	};

	bool SameTargetViews(const TargetViews& left, const TargetViews& right);
}
