#include "Overlay/Hud/BossPickHud.h"

#include "Core/Text/Language.h"
#include "D3D9/Draw/QuadRenderer.h"
#include "Game/Battle/BossRules.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Menus/BossPick.h"
#include "Overlay/Native/KeyGlyph.h"
#include "Overlay/Native/NativeDraw.h"

#include <cstdint>

namespace {

constexpr float kMargin = 24.0f;
constexpr float kCentreY = 662.0f;
constexpr float kHeight = 34.0f;
constexpr float kPadding = 10.0f;
constexpr float kGap = 6.0f;
constexpr float kEdge = 2.0f;
constexpr float kPixels = 19.0f;
constexpr float kKeySize = 26.0f;

constexpr uint32_t kText = 0xFFFFFFFF;
constexpr uint32_t kOffPanel = 0xD0222326;
constexpr uint32_t kOffEdge = 0xFF7A7D82;
constexpr uint32_t kOnPanel = 0xE0A01010;
constexpr uint32_t kOnEdge = 0xFFFF4040;

void Draw(const NativeDraw::Frame& frame, int side)
{
	const bool on = BossPick::IsOn(side);
	const bool picking = BossPick::IsPicking(side);

	if (!on && !picking)
		return;

	const char* const text = on ? Tr("Boss Hilda: on") : Tr("Boss Hilda: off");
	const float key = picking ? KeyGlyph::Width(GameOffsets::kMenuKeyShortcut, kKeySize) + kGap : 0.0f;
	const float width = kPadding * 2.0f + key + NativeDraw::Width(frame, text, kPixels);
	const float left = side == 0 ? kMargin : NativeDraw::kReferenceWidth - kMargin - width;
	const float top = kCentreY - kHeight * 0.5f;

	QuadRenderer::FillRect(frame.X(left), frame.Y(top), frame.S(width), frame.S(kHeight), on ? kOnPanel : kOffPanel);
	QuadRenderer::FillRect(frame.X(left), frame.Y(top + kHeight - kEdge), frame.S(width), frame.S(kEdge),
		on ? kOnEdge : kOffEdge);

	if (picking)
	{
		KeyGlyph::Draw(GameOffsets::kMenuKeyShortcut, frame.X(left + kPadding), frame.Y(kCentreY - kKeySize * 0.5f),
			frame.S(kKeySize));
	}

	NativeDraw::Text(frame, text, left + kPadding + key, kCentreY, kPixels, kText);
}

}

void BossPickHud::Render(IDirect3DDevice9* device)
{
	const bool offered[BossRules::kSides] = { BossPick::IsOffered(0), BossPick::IsOffered(1) };
	NativeDraw::Frame frame = {};

	if ((!offered[0] && !offered[1]) || BossPick::IsSelectionOver() || !NativeDraw::Begin(device, frame))
		return;

	for (int side = 0; side < BossRules::kSides; ++side)
	{
		if (offered[side])
			Draw(frame, side);
	}
}
