#include "Overlay/Hud/ReloadMeterHud.h"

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
#include "Training/Meter/ReloadMeter.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace {

constexpr float kPanelWidth = 248.0f;
constexpr float kPaddingX = 8.0f;
constexpr float kPaddingY = 7.0f;
constexpr float kHeaderHeight = 14.0f;
constexpr float kBarHeight = 12.0f;
constexpr float kLineHeight = 14.0f;
constexpr float kGap = 4.0f;

constexpr float kHeaderScale = 0.48f;
constexpr float kBodyScale = 0.50f;
constexpr float kSubScale = 0.45f;

constexpr float kAnchorMarginX = 0.14f;
constexpr float kAnchorTopY = 0.135f;

constexpr uint32_t kPanelBg = 0xCC11131A;
constexpr uint32_t kPanelBorder = 0x70A8B4CC;
constexpr uint32_t kHeaderText = 0xFFD8E0F0;
constexpr uint32_t kSideText = 0xFF8C98B0;
constexpr uint32_t kTextMuted = 0xFF9AA4B8;
constexpr uint32_t kTextShadow = 0xE0000000;

constexpr uint32_t kBarBg = 0xE00C0E14;
constexpr uint32_t kBarBorder = 0x58FFFFFF;
constexpr uint32_t kZoneFill = 0xA0228A4C;
constexpr uint32_t kZoneJust = 0xC0D8A828;
constexpr uint32_t kZoneCenter = 0xD0FFFFFF;
constexpr uint32_t kCursorLive = 0xFFFFFFFF;

constexpr uint32_t kColJust = 0xFFFFE068;
constexpr uint32_t kColHit = 0xFF68F098;
constexpr uint32_t kColEarly = 0xFFFFB048;
constexpr uint32_t kColLate = 0xFFFF6E74;
constexpr uint32_t kColMiss = 0xFFD06068;

void DrawShadowText(const char* text, float x, float y, float scale, uint32_t colour)
{
	GameFont::Draw(text, x + 1.0f, y + 1.0f, scale, kTextShadow);
	GameFont::Draw(text, x, y, scale, colour);
}

float FrameFraction(int frame)
{
	const int clamped = (std::max)(0, (std::min)(frame, ReloadMeter::kBarMaxFrame));
	return static_cast<float>(clamped) / static_cast<float>(ReloadMeter::kBarMaxFrame);
}

uint32_t ColourFor(const ReloadMeter::Attempt& attempt)
{
	switch (attempt.outcome)
	{
	case ReloadMeter::Outcome::Hit:
		return attempt.frame == ReloadMeter::kWindowStart ? kColJust : kColHit;
	case ReloadMeter::Outcome::Early:
		return kColEarly;
	case ReloadMeter::Outcome::Late:
		return kColLate;
	case ReloadMeter::Outcome::NoPress:
		return kColMiss;
	default:
		return kTextMuted;
	}
}

void DrawBar(const ReloadMeter::Snapshot& snap, float x, float y, float width, float height, float s)
{
	QuadRenderer::FillRect(x, y, width, height, kBarBg);

	const float zoneLeft = x + width * FrameFraction(ReloadMeter::kWindowStart);
	const float zoneRight = x + width * FrameFraction(ReloadMeter::kWindowEnd + 1);
	QuadRenderer::FillRect(zoneLeft, y + 1.0f, (std::max)(2.0f, zoneRight - zoneLeft), height - 2.0f, kZoneFill);

	const float justRight = x + width * FrameFraction(ReloadMeter::kWindowStart + 1);
	QuadRenderer::FillRect(zoneLeft, y + 1.0f, (std::max)(2.0f, justRight - zoneLeft), height - 2.0f, kZoneJust);

	const float centerX = x + width * FrameFraction(ReloadMeter::kWindowCenter);
	QuadRenderer::FillRect(centerX, y + 1.0f, (std::max)(1.0f, s), height - 2.0f, kZoneCenter);

	const float markerW = (std::max)(2.0f, 2.5f * s);
	if (snap.last.outcome == ReloadMeter::Outcome::Hit ||
		snap.last.outcome == ReloadMeter::Outcome::Early ||
		snap.last.outcome == ReloadMeter::Outcome::Late)
	{
		const float mx = x + width * FrameFraction(snap.last.frame) - markerW * 0.5f;
		QuadRenderer::FillRect(mx, y - 1.0f, markerW, height + 2.0f, ColourFor(snap.last));
	}

	if (snap.active && snap.currentFrame > 0)
	{
		const float cx = x + width * FrameFraction(snap.currentFrame) - markerW * 0.5f;
		QuadRenderer::FillRect(cx, y - 1.0f, markerW, height + 2.0f, kCursorLive);
	}

	QuadRenderer::StrokeRect(x, y, width, height, (std::max)(1.0f, s), kBarBorder);
}

void FormatLast(const ReloadMeter::Attempt& attempt, char* out, size_t size)
{
	switch (attempt.outcome)
	{
	case ReloadMeter::Outcome::Hit:
		sprintf_s(out, size, "%dF  HIT  (%+dF)", attempt.frame, attempt.recoveryDelta);
		return;
	case ReloadMeter::Outcome::Early:
		sprintf_s(out, size, "%dF  EARLY (%dF)", attempt.frame, attempt.windowDelta);
		return;
	case ReloadMeter::Outcome::Late:
		sprintf_s(out, size, "%dF  LATE (+%dF)", attempt.frame, attempt.windowDelta);
		return;
	case ReloadMeter::Outcome::NoPress:
		sprintf_s(out, size, "MISSED (no press)");
		return;
	default:
		sprintf_s(out, size, "Window: %d-%dF", ReloadMeter::kWindowStart, ReloadMeter::kWindowEnd);
		return;
	}
}

void DrawPanel(int player, const ReloadMeter::Snapshot& snap, float viewW, float viewH, float s)
{
	const float padX = kPaddingX * s;
	const float padY = kPaddingY * s;
	const float panelW = kPanelWidth * s;
	const float headerH = kHeaderHeight * s;
	const float barH = kBarHeight * s;
	const float lineH = kLineHeight * s;
	const float gap = kGap * s;
	const bool showAllLine = snap.pressedAttempts > 0;
	const int lines = showAllLine ? 3 : 2;
	const float panelH = padY * 2.0f + headerH + gap + barH + gap + lineH * lines + gap * (lines - 1);

	const float panelX = player == 0
		? viewW * kAnchorMarginX
		: viewW * (1.0f - kAnchorMarginX) - panelW;
	const float panelY = viewH * MatchLabelsHud::PanelTop(kAnchorTopY);

	QuadRenderer::FillRect(panelX, panelY, panelW, panelH, kPanelBg);
	QuadRenderer::StrokeRect(panelX, panelY, panelW, panelH, (std::max)(1.0f, s), kPanelBorder);

	const float headerScale = kHeaderScale * s;
	const float headerTextH = GameFont::GetLineHeight() * headerScale;
	float y = panelY + padY;
	DrawShadowText("ELTNUM RELOAD", panelX + padX, y + (headerH - headerTextH) * 0.5f, headerScale, kHeaderText);

	const char* const side = player == 0 ? "P1" : "P2";
	DrawShadowText(side, panelX + panelW - padX - GameFont::MeasureWidth(side, headerScale),
		y + (headerH - headerTextH) * 0.5f, headerScale, kSideText);

	y += headerH + gap;
	DrawBar(snap, panelX + padX, y, panelW - padX * 2.0f, barH, s);

	y += barH + gap;
	const float bodyScale = kBodyScale * s;
	char lastLine[64] = {};
	FormatLast(snap.last, lastLine, sizeof(lastLine));
	DrawShadowText(lastLine, panelX + padX, y, bodyScale, ColourFor(snap.last));

	y += lineH + gap;
	const float subScale = kSubScale * s;
	char statsLine[64] = {};
	if (snap.hits > 0)
	{
		const int pct = (snap.hits * 100 + snap.attempts / 2) / snap.attempts;
		const double avgHit = static_cast<double>(snap.sumHitFrame) / static_cast<double>(snap.hits);
		sprintf_s(statsLine, "Hit: %d%% (%d/%d)  Avg: %.1fF", pct, snap.hits, snap.attempts, avgHit);
	}
	else if (snap.attempts > 0)
	{
		sprintf_s(statsLine, "Hit: 0%% (0/%d)  Avg: --", snap.attempts);
	}
	else
	{
		sprintf_s(statsLine, "Hit: --  Avg: --");
	}
	DrawShadowText(statsLine, panelX + padX, y, subScale, kHeaderText);

	if (!showAllLine)
		return;

	y += lineH + gap;
	char allLine[64] = {};
	const double avgAll = static_cast<double>(snap.sumPressedFrame) / static_cast<double>(snap.pressedAttempts);
	sprintf_s(allLine, "All: %.1fF  Streak: %d (best %d)", avgAll, snap.streak, snap.bestStreak);
	DrawShadowText(allLine, panelX + padX, y, subScale, kTextMuted);
}

}

bool ReloadMeterHud::IsVisible()
{
	return g_modVals.reloadMeter;
}

void ReloadMeterHud::SetVisible(bool visible)
{
	g_modVals.reloadMeter = visible;
	Settings::SaveInt("Training", "ReloadMeter", visible ? 1 : 0);
}

void ReloadMeterHud::Render(IDirect3DDevice9* device)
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

	ReloadMeter::Snapshot snaps[ReloadMeter::kPlayers] = {};
	bool any = false;
	for (int player = 0; player < ReloadMeter::kPlayers; ++player)
	{
		if (ReloadMeter::GetSnapshot(player, snaps[player]))
			any = true;
	}

	if (!any)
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

	for (int player = 0; player < ReloadMeter::kPlayers; ++player)
	{
		if (snaps[player].isEltnum)
			DrawPanel(player, snaps[player], viewW, viewH, scale);
	}
}
