#include "Overlay/Hud/PeerMenuHud.h"

#include "Core/Config/interfaces.h"
#include "D3D9/Draw/QuadRenderer.h"
#include "D3D9/Draw/SystemText.h"
#include "Game/Files/GameLanguage.h"
#include "Game/Menus/GameWords.h"
#include "Game/Menus/TrainingMenu.h"
#include "Network/OnlineTrainingBattle.h"
#include "Network/OnlineTrainingMenuShare.h"
#include "Overlay/Native/NativeDraw.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace {

using NativeDraw::Frame;
using OnlineTrainingMenuView::Row;
using OnlineTrainingMenuView::View;

constexpr float kMargin = 20.0f;
constexpr float kPanelTop = 190.0f;
constexpr float kPanelWidth = 500.0f;
constexpr float kPadding = 10.0f;
constexpr float kTitleHeight = 26.0f;
constexpr float kRowHeight = 21.0f;
constexpr float kTextPixels = 14.0f;
constexpr float kWordWidth = 240.0f;
constexpr float kValueWidth = kPanelWidth - kWordWidth - kPadding * 3.0f;
// Where the game draws its rows, in its 1280x720 menu.
constexpr float kNativeRowLeft = 220.0f;
constexpr float kNativeRowWidth = 960.0f;
constexpr float kNativeRowHeight = 32.0f;
constexpr float kNativeFirstRowCentreY = 160.0f;
constexpr float kNativeRowStep = 36.0f;
constexpr float kEdge = 2.0f;
constexpr float kStripCentreY = 647.0f;
constexpr float kStripHeight = 26.0f;

constexpr uint32_t kPanel = 0xC0222326;
constexpr uint32_t kPlayerColour[] = { 0xE0D00000, 0xE01048D8 };
constexpr uint32_t kRowGlow[] = { 0x40FF2020, 0x403078FF };
constexpr uint32_t kRowEdge[] = { 0xFFFF2020, 0xFF3078FF };
constexpr uint32_t kText = 0xFFFFFFFF;
constexpr unsigned kWesternCodePage = 1252;

struct Words
{
	char title[NativeDraw::kLineBytes];
	char word[OnlineTrainingMenuView::kMaxRows][NativeDraw::kWordBytes];
	char value[OnlineTrainingMenuView::kMaxRows][NativeDraw::kWordBytes];
};

View g_translated = {};
Words g_words = {};
SystemText::Style g_style = SystemText::kInterface;
IDirect3DDevice9* g_device = nullptr;

void Translate(const View& menu, int side)
{
	if (OnlineTrainingMenuView::Same(menu, g_translated))
		return;

	g_translated = menu;
	g_style.codePage = GameLanguage::CodePage();

	char title[NativeDraw::kWordBytes] = {};
	GameWords::ToPlayerLanguage(menu.title, title, sizeof(title));
	sprintf_s(g_words.title, "%dP - %s", side + 1, title);

	for (int i = 0; i < menu.rowCount; ++i)
	{
		GameWords::ToPlayerLanguage(menu.rows[i].word, g_words.word[i], sizeof(g_words.word[i]));
		GameWords::ToPlayerLanguage(menu.rows[i].value, g_words.value[i], sizeof(g_words.value[i]));
	}
}

void Fill(const Frame& frame, float x, float y, float width, float height, uint32_t colour)
{
	QuadRenderer::FillRect(frame.X(x), frame.Y(y), frame.S(width), frame.S(height), colour);
}

void ClippedSystemText(const Frame& frame, const char* text, float x, float centreY, float width)
{
	SystemText::Image image = {};

	if (!SystemText::Render(g_device, text, static_cast<int>(frame.S(kTextPixels) + 0.5f), image, g_style))
		return;

	const float shown = (std::min)(image.width, frame.S(width));
	QuadRenderer::TexturedRect(image.texture, frame.X(x), frame.Y(centreY) - image.height * 0.5f, shown, image.height,
		0.0f, 0.0f, image.u * shown / image.width, image.v, kText);
}

// The menu font only has Western letters.
void FittedText(const Frame& frame, const char* text, float x, float centreY, float width)
{
	if (g_style.codePage != kWesternCodePage)
	{
		ClippedSystemText(frame, text, x, centreY, width);
		return;
	}

	char fitted[NativeDraw::kLineBytes] = {};
	NativeDraw::Text(frame, NativeDraw::Fit(frame, text, kTextPixels, width, fitted, sizeof(fitted)), x, centreY,
		kTextPixels, kText);
}

void DrawPanel(const Frame& frame, const View& menu, int side)
{
	const float left = side == 0 ? kMargin : NativeDraw::kReferenceWidth - kMargin - kPanelWidth;
	const float rowsTop = kPanelTop + kTitleHeight;

	Fill(frame, left, kPanelTop, kPanelWidth, kTitleHeight, kPlayerColour[side]);
	Fill(frame, left, rowsTop, kPanelWidth, kRowHeight * static_cast<float>(menu.rowCount), kPanel);
	FittedText(frame, g_words.title, left + kPadding, kPanelTop + kTitleHeight * 0.5f, kPanelWidth - kPadding * 2.0f);

	for (int i = 0; i < menu.rowCount; ++i)
	{
		const float top = rowsTop + kRowHeight * static_cast<float>(i);
		const float centreY = top + kRowHeight * 0.5f;

		if (i == menu.cursor)
			Fill(frame, left, top, kPanelWidth, kRowHeight, kPlayerColour[side]);

		FittedText(frame, g_words.word[i], left + kPadding, centreY, kWordWidth);
		FittedText(frame, g_words.value[i], left + kPadding * 2.0f + kWordWidth, centreY, kValueWidth);
	}
}

int PeerRowInMyMenu(void* menu, const View& peer)
{
	TrainingMenu::ShownPage mine = {};

	if (peer.cursor < 0 || peer.cursor >= peer.rowCount || !TrainingMenu::ShowsNativeRows(menu) ||
		!TrainingMenu::ReadShownPage(menu, mine))
		return OnlineTrainingMenuView::kNoRow;

	for (int i = 0; i < mine.rowCount; ++i)
	{
		if (mine.rows[i].id == peer.rows[peer.cursor].id)
			return i;
	}

	return OnlineTrainingMenuView::kNoRow;
}

void DrawPeerCursor(const Frame& frame, const View& menu, int side)
{
	const int row = PeerRowInMyMenu(TrainingMenu::LiveMenu(), menu);

	if (row == OnlineTrainingMenuView::kNoRow)
		return;

	const float top = kNativeFirstRowCentreY + kNativeRowStep * static_cast<float>(row) - kNativeRowHeight * 0.5f;

	Fill(frame, kNativeRowLeft, top, kNativeRowWidth, kNativeRowHeight, kRowGlow[side]);
	Fill(frame, kNativeRowLeft, top, kNativeRowWidth, kEdge, kRowEdge[side]);
	Fill(frame, kNativeRowLeft, top + kNativeRowHeight - kEdge, kNativeRowWidth, kEdge, kRowEdge[side]);
	Fill(frame, kNativeRowLeft, top, kEdge, kNativeRowHeight, kRowEdge[side]);
	Fill(frame, kNativeRowLeft + kNativeRowWidth - kEdge, top, kEdge, kNativeRowHeight, kRowEdge[side]);
}

void DrawStrip(const Frame& frame, const View& menu, int side)
{
	char line[NativeDraw::kLineBytes] = {};
	const bool onRow = menu.cursor >= 0 && menu.cursor < menu.rowCount;
	_snprintf_s(line, _TRUNCATE, "%s > %s  %s", g_words.title, onRow ? g_words.word[menu.cursor] : "",
		onRow ? g_words.value[menu.cursor] : "");

	const float width = NativeDraw::kReferenceWidth - kMargin * 2.0f;
	Fill(frame, kMargin, kStripCentreY - kStripHeight * 0.5f, width, kStripHeight, kPlayerColour[side]);
	FittedText(frame, line, kMargin + kPadding, kStripCentreY, width - kPadding * 2.0f);
}

}

void PeerMenuHud::Render(IDirect3DDevice9* device)
{
	if (g_modVals.streamerMode || !OnlineTrainingBattle::IsActive())
		return;

	const View* const menu = OnlineTrainingMenuShare::PeerMenu();
	const int side = OnlineTrainingBattle::PeerSide();
	Frame frame = {};

	if (menu == nullptr || side < 0 || !NativeDraw::Begin(device, frame))
		return;

	g_device = device;
	Translate(*menu, side);

	if (!TrainingMenu::IsActive())
	{
		DrawPanel(frame, *menu, side);
		return;
	}

	DrawPeerCursor(frame, *menu, side);
	DrawStrip(frame, *menu, side);
}
