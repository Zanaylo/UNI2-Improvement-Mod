#include "Overlay/Hud/ChargeMeterHud.h"

#include "Overlay/Hud/MatchLabelsHud.h"
#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Draw/GameFont.h"
#include "D3D9/Draw/QuadRenderer.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Menus/TrainingMenu.h"
#include "Training/FrameStepper.h"
#include "Training/Meter/ChargeReader.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace {

constexpr int kPlayers = 2;

constexpr float kPanelWidth = 286.0f;
constexpr float kPaddingX = 8.0f;
constexpr float kPaddingY = 7.0f;
constexpr float kHeaderHeight = 15.0f;
constexpr float kHeaderGap = 5.0f;

constexpr float kDirWidth = 18.0f;
constexpr float kBarHeight = 14.0f;
constexpr float kBarWidth = 136.0f;
constexpr float kSubBarGap = 2.0f;
constexpr float kSubBarHeight = 3.0f;
constexpr float kRowGap = 5.0f;
constexpr float kSectionGap = 8.0f;
constexpr float kRowStep = kBarHeight + kSubBarGap + kSubBarHeight + kRowGap;

constexpr float kColGap = 6.0f;
constexpr float kCountWidth = 54.0f;
constexpr float kStatusGap = 4.0f;

constexpr float kHeaderTextScale = 0.50f;
constexpr float kRowTextScale = 0.52f;
constexpr float kBadgeTextScale = 0.50f;

constexpr float kAnchorMarginX = 0.14f;
constexpr float kAnchorTopY = 0.135f;

constexpr uint32_t kPanelBg = 0xCC11131A;
constexpr uint32_t kPanelBorder = 0x70A8B4CC;
constexpr uint32_t kSectionDivider = 0x48A8B4CC;
constexpr uint32_t kHeaderText = 0xFFD8E0F0;
constexpr uint32_t kSideText = 0xFF8C98B0;

constexpr uint32_t kDirIdleBg = 0xD01C202C;
constexpr uint32_t kDirHeldBg = 0xFF2878B8;
constexpr uint32_t kDirReadyBg = 0xFF228A4C;
constexpr uint32_t kDirMaxBg = 0xFFB88A1C;
constexpr uint32_t kDirBorder = 0x60FFFFFF;

constexpr uint32_t kBarBg = 0xE00C0E14;
constexpr uint32_t kBarBorderIdle = 0x48FFFFFF;
constexpr uint32_t kBarBorderReady = 0xFFFFFFFF;
constexpr uint32_t kBarBorderMax = 0xFFFFE070;
constexpr uint32_t kBarBorderOvercharge = 0xFFFF6868;

constexpr uint32_t kFillActive = 0xFF42B8FF;
constexpr uint32_t kFillPartEven = 0xFF2B7FC4;
constexpr uint32_t kFillPartOdd = 0xFF56D8D0;
constexpr uint32_t kFillBankedEven = 0xFFD09838;
constexpr uint32_t kFillBankedOdd = 0xFFAE7826;
constexpr uint32_t kFillSecondary = 0xFFB4E648;
constexpr uint32_t kFillReady = 0xFF3CE078;
constexpr uint32_t kFillReadyPart = 0xFF60F0A4;
constexpr uint32_t kFillTierBase = 0xFF1F6A3C;
constexpr uint32_t kFillTierMax = 0xFFFFD84A;
constexpr uint32_t kFillOvercharge = 0xFFD0444C;

constexpr uint32_t kPartitionDivider = 0xFFFFE060;
constexpr uint32_t kThresholdIdle = 0xD0FFE070;
constexpr uint32_t kThresholdHit = 0xFFFFFFFF;

constexpr uint32_t kSubBarTrack = 0x90080A10;
constexpr uint32_t kSubBarGrace = 0xFF70F8A8;
constexpr uint32_t kSubBarPartition = 0xFFFFA830;

constexpr uint32_t kTextPrimary = 0xFFFFFFFF;
constexpr uint32_t kTextMuted = 0xFF9AA4B8;
constexpr uint32_t kTextReady = 0xFF68F098;
constexpr uint32_t kTextMax = 0xFFFFE068;
constexpr uint32_t kTextSecondary = 0xFFC8F060;
constexpr uint32_t kTextPartition = 0xFFFFC048;
constexpr uint32_t kTextOvercharge = 0xFFFF6E74;
constexpr uint32_t kTextShadow = 0xE0000000;

const char* DirectionLabel(ChargeMeter::Direction dir)
{
	switch (dir)
	{
	case ChargeMeter::Dir_Back:
		return "4";
	case ChargeMeter::Dir_Down:
		return "2";
	case ChargeMeter::Dir_Forward:
		return "6";
	case ChargeMeter::Dir_Up:
		return "8";
	case ChargeMeter::Dir_ButtonA:
		return "A";
	case ChargeMeter::Dir_ButtonB:
		return "B";
	case ChargeMeter::Dir_ButtonC:
		return "C";
	}

	return "?";
}

const char* CharacterLabel(int charaId)
{
	if (charaId == ChargeMeter::kCharaVatista)
		return "VATISTA";

	if (charaId == ChargeMeter::kCharaWaldstein)
		return "WALDSTEIN";

	if (charaId == ChargeMeter::kCharaHilda)
		return "HILDA";

	if (charaId == ChargeMeter::kCharaKuon)
		return "KUON";

	return "CHARGE";
}

void DrawShadowText(const char* text, float x, float y, float scale, uint32_t color)
{
	const float offset = scale * 1.4f;
	GameFont::Draw(text, x + offset, y + offset, scale, kTextShadow);
	GameFont::Draw(text, x, y, scale, color);
}

uint32_t SegmentColor(const ChargeMeter::SlotState& slot, int index, int count)
{
	const bool isNewest = (index == count - 1);

	if (slot.overcharged)
		return (slot.holding && isNewest) ? kFillActive : kFillOvercharge;

	if (slot.ready)
	{
		if (count <= 1)
			return kFillReady;

		return (index & 1) == 0 ? kFillReady : kFillReadyPart;
	}

	if (slot.secondaryReady)
		return kFillSecondary;

	if (slot.inPartitionGap)
		return (index & 1) == 0 ? kFillBankedEven : kFillBankedOdd;

	if (isNewest && slot.holding)
		return kFillActive;

	return (index & 1) == 0 ? kFillPartEven : kFillPartOdd;
}

void DrawProgressBar(const ChargeMeter::SlotState& slot, float x, float y, float w, float h, float s)
{
	QuadRenderer::FillRect(x, y, w, h, kBarBg);

	if (slot.tierCount > 0 && slot.tierLevel > 0)
	{
		const bool isMax = slot.tierLevel >= slot.tierCount;
		if (isMax)
		{
			QuadRenderer::FillRect(x, y, w, h, kFillTierMax);
			QuadRenderer::StrokeRect(x, y, w, h, (std::max)(1.0f, 1.0f * s), kBarBorderMax);
			return;
		}

		QuadRenderer::FillRect(x, y, w, h, kFillTierBase);
		const int span = slot.tierTargetFrames - slot.tierStartFrames;
		const float ratio = span > 0
			? (std::min)(1.0f, static_cast<float>(slot.totalFrames - slot.tierStartFrames) / span)
			: 1.0f;
		if (ratio > 0.0f)
			QuadRenderer::FillRect(x, y, w * ratio, h, kFillReady);

		QuadRenderer::StrokeRect(x, y, w, h, (std::max)(1.0f, 1.0f * s), kBarBorderReady);
		return;
	}

	const int required = slot.requiredFrames > 0 ? slot.requiredFrames : 1;
	int displayCount = slot.segmentCount;
	int displaySegs[ChargeMeter::kMaxSegments] = {};

	if (displayCount > 0)
	{
		int trim = slot.totalFrames > required ? slot.totalFrames - required : 0;
		int outCount = 0;

		for (int i = 0; i < displayCount; ++i)
		{
			int len = slot.segments[i];
			if (trim > 0)
			{
				const int take = (std::min)(trim, len);
				len -= take;
				trim -= take;
			}

			if (len > 0)
				displaySegs[outCount++] = len;
		}

		displayCount = outCount;
	}

	int cursorFrames = 0;
	for (int i = 0; i < displayCount; ++i)
	{
		const float segX = x + w * (static_cast<float>(cursorFrames) / required);
		const int nextFrames = (std::min)(required, cursorFrames + displaySegs[i]);
		const float segW = x + w * (static_cast<float>(nextFrames) / required) - segX;

		if (segW > 0.0f)
			QuadRenderer::FillRect(segX, y, segW, h, SegmentColor(slot, i, displayCount));

		if (i > 0)
		{
			const float dividerW = (std::max)(1.5f, 2.0f * s);
			QuadRenderer::FillRect(segX - dividerW * 0.5f, y, dividerW, h, kPartitionDivider);
		}

		cursorFrames = nextFrames;
	}

	if (slot.secondaryRequiredFrames > 0 && slot.secondaryRequiredFrames < required)
	{
		const float tickX = x + w * (static_cast<float>(slot.secondaryRequiredFrames) / required);
		const float tickW = (std::max)(1.5f, 1.5f * s);
		QuadRenderer::FillRect(tickX - tickW * 0.5f, y - 1.0f * s, tickW, h + 2.0f * s,
			slot.secondaryReady ? kThresholdHit : kThresholdIdle);
	}

	uint32_t border = kBarBorderIdle;
	if (slot.overcharged)
		border = kBarBorderOvercharge;
	else if (slot.ready)
		border = kBarBorderReady;

	QuadRenderer::StrokeRect(x, y, w, h, (std::max)(1.0f, 1.0f * s), border);
}

void DrawSubBar(const ChargeMeter::SlotState& slot, float x, float y, float w, float h)
{
	if ((slot.ready || slot.secondaryReady) && slot.graceRemaining > 0 && slot.graceTotal > 0)
	{
		const float ratio = static_cast<float>(slot.graceRemaining) / static_cast<float>(slot.graceTotal);
		QuadRenderer::FillRect(x, y, w, h, kSubBarTrack);
		QuadRenderer::FillRect(x, y, w * (std::min)(1.0f, ratio), h, kSubBarGrace);
		return;
	}

	if (slot.inPartitionGap && slot.partitionGapRemaining > 0)
	{
		const float ratio = static_cast<float>(slot.partitionGapRemaining) /
			static_cast<float>(ChargeMeter::kMaxPartitionGap);
		QuadRenderer::FillRect(x, y, w, h, kSubBarTrack);
		QuadRenderer::FillRect(x, y, w * (std::min)(1.0f, ratio), h, kSubBarPartition);
	}
}

void FormatStatus(const ChargeMeter::SlotState& slot, char* out, size_t size, uint32_t& outColor)
{
	out[0] = '\0';
	outColor = kTextMuted;

	if (slot.overcharged)
	{
		sprintf_s(out, size, "OVR");
		outColor = kTextOvercharge;
		return;
	}

	if (slot.tierCount > 0 && slot.tierLevel > 0)
	{
		const bool isMax = slot.tierLevel >= slot.tierCount;
		outColor = isMax ? kTextMax : kTextReady;
		if (slot.graceRemaining > 0)
		{
			if (isMax)
				sprintf_s(out, size, "MAX G%d", slot.graceRemaining);
			else
				sprintf_s(out, size, "L%d G%d", slot.tierLevel, slot.graceRemaining);
		}
		else if (isMax)
		{
			sprintf_s(out, size, "MAX");
		}
		else
		{
			sprintf_s(out, size, "LV%d", slot.tierLevel);
		}
		return;
	}

	if (slot.ready)
	{
		outColor = kTextReady;
		if (slot.graceRemaining > 0)
			sprintf_s(out, size, "G%d", slot.graceRemaining);
		else if (slot.readyPartitioned && slot.partitionCount > 0)
			sprintf_s(out, size, "OK P%d", slot.partitionCount);
		else
			sprintf_s(out, size, "OK");
		return;
	}

	if (slot.secondaryReady)
	{
		outColor = kTextSecondary;
		if (slot.graceRemaining > 0)
			sprintf_s(out, size, "A G%d", slot.graceRemaining);
		else if (slot.partitionCount > 0)
			sprintf_s(out, size, "A P%d", slot.partitionCount);
		else
			sprintf_s(out, size, "A");
		return;
	}

	if (slot.inPartitionGap)
	{
		outColor = kTextPartition;
		sprintf_s(out, size, "G%d", slot.partitionGapRemaining);
		return;
	}

	if (slot.partitionCount > 0)
	{
		outColor = kTextPartition;
		sprintf_s(out, size, "P%d", slot.partitionCount);
	}
}

void DrawRow(const ChargeMeter::SlotState& slot, float x, float y, float s)
{
	const float dirW = kDirWidth * s;
	const float barH = kBarHeight * s;
	const float barW = kBarWidth * s;
	const float colGap = kColGap * s;

	uint32_t dirBg = kDirIdleBg;
	const bool isMaxTier = slot.tierCount > 0 && slot.tierLevel >= slot.tierCount;
	if (isMaxTier)
		dirBg = kDirMaxBg;
	else if (slot.ready)
		dirBg = kDirReadyBg;
	else if (slot.holding)
		dirBg = kDirHeldBg;

	QuadRenderer::FillRect(x, y, dirW, barH, dirBg);
	QuadRenderer::StrokeRect(x, y, dirW, barH, (std::max)(1.0f, 1.0f * s), kDirBorder);

	const char* const dirText = DirectionLabel(slot.direction);
	const float badgeScale = kBadgeTextScale * s;
	const float badgeH = GameFont::GetLineHeight() * badgeScale;
	const float badgeW = GameFont::MeasureWidth(dirText, badgeScale);
	DrawShadowText(dirText, x + (dirW - badgeW) * 0.5f, y + (barH - badgeH) * 0.5f, badgeScale, kTextPrimary);

	const float barX = x + dirW + colGap;
	DrawProgressBar(slot, barX, y, barW, barH, s);
	DrawSubBar(slot, barX, y + barH + kSubBarGap * s, barW, kSubBarHeight * s);

	const int shownFrames = (std::min)(slot.totalFrames, slot.requiredFrames);
	char countText[16] = {};
	sprintf_s(countText, "%2d/%d", shownFrames, slot.requiredFrames);

	const float textScale = kRowTextScale * s;
	const float textH = GameFont::GetLineHeight() * textScale;
	const float textY = y + (barH - textH) * 0.5f;
	const float countX = barX + barW + colGap;
	const uint32_t countColor = isMaxTier
		? kTextMax
		: (slot.ready ? kTextReady : (slot.totalFrames > 0 ? kTextPrimary : kTextMuted));
	DrawShadowText(countText, countX, textY, textScale, countColor);

	char statusText[16] = {};
	uint32_t statusColor = kTextMuted;
	FormatStatus(slot, statusText, sizeof(statusText), statusColor);

	if (statusText[0] != '\0')
		DrawShadowText(statusText, countX + kCountWidth * s + kStatusGap * s, textY, textScale, statusColor);
}

void DrawPanel(int player, const ChargeReader::PlayerState& state, float viewW, float viewH, float s)
{
	const float panelW = kPanelWidth * s;
	const float padX = kPaddingX * s;
	const float padY = kPaddingY * s;
	const float headerH = kHeaderHeight * s;
	const float headerGap = kHeaderGap * s;
	const float rowStep = kRowStep * s;
	const float sectionGap = kSectionGap * s;

	int buttonSplit = -1;
	for (int i = 1; i < state.slotCount; ++i)
	{
		if (ChargeMeter::IsButtonDirection(state.slots[i].direction) &&
			!ChargeMeter::IsButtonDirection(state.slots[i - 1].direction))
		{
			buttonSplit = i;
			break;
		}
	}

	const float rowsHeight = state.slotCount > 0
		? state.slotCount * rowStep - kRowGap * s + (buttonSplit > 0 ? sectionGap : 0.0f)
		: 0.0f;
	const float panelH = padY * 2.0f + headerH + headerGap + rowsHeight;

	const float panelX = player == 0
		? viewW * kAnchorMarginX
		: viewW * (1.0f - kAnchorMarginX) - panelW;
	const float panelY = viewH * MatchLabelsHud::PanelTop(kAnchorTopY);

	QuadRenderer::FillRect(panelX, panelY, panelW, panelH, kPanelBg);
	QuadRenderer::StrokeRect(panelX, panelY, panelW, panelH, (std::max)(1.0f, 1.0f * s), kPanelBorder);

	const float headerScale = kHeaderTextScale * s;
	const float headerTextH = GameFont::GetLineHeight() * headerScale;
	const float headerY = panelY + padY + (headerH - headerTextH) * 0.5f;

	DrawShadowText(CharacterLabel(state.charaId), panelX + padX, headerY, headerScale, kHeaderText);

	const char* const sideLabel = player == 0 ? "P1" : "P2";
	const float sideW = GameFont::MeasureWidth(sideLabel, headerScale);
	DrawShadowText(sideLabel, panelX + panelW - padX - sideW, headerY, headerScale, kSideText);

	float rowY = panelY + padY + headerH + headerGap;
	for (int i = 0; i < state.slotCount; ++i)
	{
		if (i == buttonSplit)
		{
			const float lineH = (std::max)(1.0f, 1.0f * s);
			const float lineY = rowY - kRowGap * s + (kRowGap * s + sectionGap - lineH) * 0.5f;
			QuadRenderer::FillRect(panelX + padX, lineY, panelW - padX * 2.0f, lineH, kSectionDivider);
			rowY += sectionGap;
		}

		DrawRow(state.slots[i], panelX + padX, rowY, s);
		rowY += rowStep;
	}
}

}

bool ChargeMeterHud::IsVisible()
{
	return g_modVals.chargeMeter;
}

void ChargeMeterHud::SetVisible(bool visible)
{
	g_modVals.chargeMeter = visible;
	Settings::SaveInt("Training", "ChargeMeter", visible ? 1 : 0);
}

void ChargeMeterHud::Render(IDirect3DDevice9* device)
{
	if (!IsVisible() || device == nullptr)
		return;

	if (!GameState::AllowsTrainingOverlays() ||
		!GameState::IsPracticeBattle() || !GameState::IsInMatch() || TrainingMenu::IsActive())
	{
		return;
	}

	if (!GameState::IsBattleTicking() && !FrameStepper::IsPaused())
		return;

	ChargeReader::PlayerState states[kPlayers] = {};
	bool anyActive = false;

	for (int player = 0; player < kPlayers; ++player)
	{
		if (ChargeReader::ReadPlayer(player, states[player]))
			anyActive = true;
	}

	if (!anyActive)
		return;

	GameFont::Ensure(device);
	if (!GameFont::IsLoaded() || GameFont::GetLineHeight() <= 0.0f)
		return;

	D3DVIEWPORT9 viewport = {};
	if (FAILED(device->GetViewport(&viewport)) || viewport.Width == 0 || viewport.Height == 0)
		return;

	const float viewW = static_cast<float>(viewport.Width);
	const float viewH = static_cast<float>(viewport.Height);
	const float scale = DeviceHooks::GetOverlayScale();

	for (int player = 0; player < kPlayers; ++player)
	{
		if (states[player].slotCount > 0)
			DrawPanel(player, states[player], viewW, viewH, scale);
	}
}
