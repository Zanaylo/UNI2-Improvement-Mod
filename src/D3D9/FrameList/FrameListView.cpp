#include "D3D9/FrameList/FrameListView.h"

#include "D3D9/Draw/QuadRenderer.h"
#include "D3D9/FrameList/FrameListProbe.h"

#include <cstdint>

namespace {

constexpr float kQueueWidth = 1280.0f;
constexpr float kQueueHeight = 720.0f;
constexpr float kThickness = 2.0f;
constexpr uint32_t kColours[FrameList::Kind_Count] = { 0xFF00E0FF, 0xFFFFD000, 0xC0FF40FF, 0x00000000 };

bool g_visible = false;

}

void FrameListView::SetVisible(bool visible)
{
	g_visible = visible;
}

bool FrameListView::IsVisible()
{
	return g_visible;
}

void FrameListView::Render(IDirect3DDevice9* device)
{
	if (!g_visible || device == nullptr)
		return;

	D3DVIEWPORT9 viewport = {};
	if (FAILED(device->GetViewport(&viewport)))
		return;

	const FrameListProbe::Outline* outlines = nullptr;
	const int count = FrameListProbe::LastOutlines(outlines);
	const float scaleX = viewport.Width / kQueueWidth;
	const float scaleY = viewport.Height / kQueueHeight;

	for (int i = 0; i < count; ++i)
	{
		const FrameListProbe::Outline& outline = outlines[i];
		const uint32_t colour = kColours[outline.kind];

		if (colour == 0)
			continue;

		QuadRenderer::StrokeRect(outline.left * scaleX, outline.top * scaleY, (outline.right - outline.left) * scaleX,
			(outline.bottom - outline.top) * scaleY, kThickness, colour);
	}
}
