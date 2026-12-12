#include "D3D9/FrameReplay/FrameRules.h"

namespace FrameReplay {

namespace {

constexpr float kChannelScale = 255.0f;
constexpr uint32_t kChannelMask = 0xff;
constexpr uint32_t kRedShift = 16;
constexpr uint32_t kGreenShift = 8;
constexpr uint32_t kAlphaShift = 24;
constexpr uint32_t kSingleSample = 1;

float Channel(uint32_t argb, uint32_t shift)
{
	return static_cast<float>((argb >> shift) & kChannelMask) / kChannelScale;
}

LONG Larger(LONG a, LONG b)
{
	return a > b ? a : b;
}

LONG Smaller(LONG a, LONG b)
{
	return a < b ? a : b;
}

D3D12_RECT Intersect(const D3D12_RECT& a, const D3D12_RECT& b)
{
	return { Larger(a.left, b.left), Larger(a.top, b.top), Smaller(a.right, b.right), Smaller(a.bottom, b.bottom) };
}

bool IsEmpty(const D3D12_RECT& rect)
{
	return rect.right <= rect.left || rect.bottom <= rect.top;
}

D3D12_RECT BoundsOf(const D3DVIEWPORT9& viewport, const RECT* scissor)
{
	const D3D12_RECT area = { static_cast<LONG>(viewport.X), static_cast<LONG>(viewport.Y),
		static_cast<LONG>(viewport.X + viewport.Width), static_cast<LONG>(viewport.Y + viewport.Height) };
	if (scissor == nullptr)
		return area;

	return Intersect(area, { scissor->left, scissor->top, scissor->right, scissor->bottom });
}

}

void ClearColour(uint32_t argb, float rgba[4])
{
	rgba[0] = Channel(argb, kRedShift);
	rgba[1] = Channel(argb, kGreenShift);
	rgba[2] = Channel(argb, 0);
	rgba[3] = Channel(argb, kAlphaShift);
}

uint32_t ClearRects(uint32_t count, const D3DRECT* rects, const D3DVIEWPORT9& viewport, const RECT* scissor, D3D12_RECT* out,
	uint32_t capacity)
{
	const D3D12_RECT bounds = BoundsOf(viewport, scissor);
	if (rects == nullptr || count == 0)
	{
		if (IsEmpty(bounds) || capacity == 0)
			return 0;

		out[0] = bounds;
		return 1;
	}

	uint32_t written = 0;
	for (uint32_t index = 0; index < count && written < capacity; ++index)
	{
		const D3D12_RECT clipped = Intersect(bounds, { rects[index].x1, rects[index].y1, rects[index].x2, rects[index].y2 });
		if (!IsEmpty(clipped))
			out[written++] = clipped;
	}

	return written;
}

bool CoversWhole(const RECT* rect, uint32_t width, uint32_t height)
{
	if (rect == nullptr)
		return true;

	return rect->left == 0 && rect->top == 0 && rect->right == static_cast<LONG>(width) && rect->bottom == static_cast<LONG>(height);
}

bool AreasCoverWhole(const D3D12_RECT* areas, uint32_t count, uint32_t width, uint32_t height)
{
	if (areas == nullptr || count != 1)
		return false;

	return areas->left == 0 && areas->top == 0 && areas->right == static_cast<LONG>(width) && areas->bottom == static_cast<LONG>(height);
}

CopyKind CopyKindOf(const SurfaceShape& from, const SurfaceShape& to, bool whole)
{
	if (!whole || from.width != to.width || from.height != to.height || from.format != to.format || to.samples != kSingleSample)
		return CopyKind::Refused;

	return from.samples > kSingleSample ? CopyKind::Resolve : CopyKind::Copy;
}

bool KeptThisTick(bool keepsContent, uint32_t usedTick, uint32_t tick)
{
	return keepsContent && usedTick == tick;
}

bool ShadowCanBeForgotten(bool droppedByGame, uint32_t usedTick, uint32_t tick, uint32_t idleTicks)
{
	return droppedByGame && tick - usedTick > idleTicks;
}

}
