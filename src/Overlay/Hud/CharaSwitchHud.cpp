#include "Overlay/Hud/CharaSwitchHud.h"

#include "Core/Text/Language.h"
#include "D3D9/Draw/QuadRenderer.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Lobby/CharaSwitch.h"
#include "Overlay/Native/NativeDraw.h"

#include <cstdint>

namespace {

using CharaSwitch::Wait;
using NativeDraw::Frame;

constexpr float kTextY = 360.0f;
constexpr float kTextPixels = 28.0f;
constexpr float kPromptRight = 1215.0f;
constexpr float kPromptGap = 6.0f;
constexpr uint32_t kText = 0xFFFFFFFF;
constexpr uint32_t kBlack = 0xFF000000;

void DrawPrompt(const Frame& frame)
{
	static const int kCancel[] = { GameOffsets::kMenuKeyCancel };

	NativeDraw::PromptBar(frame);
	const float text = NativeDraw::PromptText(frame, Tr("Leave the room"), kPromptRight);
	NativeDraw::PromptKeys(frame, kCancel, 1, kPromptRight - text - kPromptGap);
}

void DrawWaiting(const Frame& frame)
{
	const char* const text = Tr("The other player is choosing a character");

	NativeDraw::Text(frame, text, NativeDraw::kCentre - NativeDraw::Width(frame, text, kTextPixels) * 0.5f, kTextY,
		kTextPixels, kText);
	DrawPrompt(frame);
}

}

void CharaSwitchHud::Render(IDirect3DDevice9* device)
{
	const Wait wait = CharaSwitch::Waiting();

	if (wait == Wait::None)
		return;

	Frame frame = {};

	if (!NativeDraw::Begin(device, frame))
		return;

	QuadRenderer::FillRect(0.0f, 0.0f, frame.width, frame.height, kBlack);

	if (wait == Wait::ForOther)
		DrawWaiting(frame);
}
