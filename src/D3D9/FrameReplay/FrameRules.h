#pragma once

#include <d3d12.h>
#include <d3d9.h>

#include <cstdint>

namespace FrameReplay
{
	struct SurfaceShape
	{
		uint32_t width;
		uint32_t height;
		uint32_t format;
		uint32_t samples;
	};

	enum class CopyKind
	{
		Copy,
		Resolve,
		Refused,
	};

	void ClearColour(uint32_t argb, float rgba[4]);
	uint32_t ClearRects(uint32_t count, const D3DRECT* rects, const D3DVIEWPORT9& viewport, const RECT* scissor, D3D12_RECT* out,
		uint32_t capacity);
	bool CoversWhole(const RECT* rect, uint32_t width, uint32_t height);
	bool AreasCoverWhole(const D3D12_RECT* areas, uint32_t count, uint32_t width, uint32_t height);
	CopyKind CopyKindOf(const SurfaceShape& from, const SurfaceShape& to, bool whole);
	bool KeptThisTick(bool keepsContent, uint32_t usedTick, uint32_t tick);
	bool ShadowCanBeForgotten(bool droppedByGame, uint32_t usedTick, uint32_t tick, uint32_t idleTicks);
}
