#pragma once

#include "D3D9/Batch2D/PixelDiff.h"
#include "D3D9/FrameReplay/FrameCommands.h"
#include "D3D9/FrameReplay/ShadowTargets.h"

#include <d3d12.h>
#include <d3d9on12.h>

#include <cstddef>

namespace FrameReplay
{
	struct TargetResult
	{
		bool compared;
		Batch2D::DiffResult diff;
	};

	TargetResult CompareWithGame(IDirect3DDevice9On12* on12, ID3D12Device* device, FrameCommands& commands, ShadowTargets& shadows,
		Shadow& shadow, const char* bitmapLeaf, char* reason, size_t capacity);
}
