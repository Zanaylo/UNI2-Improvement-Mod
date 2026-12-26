#include "Overlay/Hud/MatchLabelsHud.h"

#include "Core/Config/interfaces.h"
#include "Core/utils.h"
#include "D3D9/Draw/SystemText.h"
#include "Game/Battle/BalanceRules.h"
#include "Game/Display/HudOpacity.h"
#include "Game/Engine/GameDraw.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Customize/PlayerTitle.h"
#include "Game/Engine/SceneWatch.h"
#include "Game/Menus/BattleCockpit.h"
#include "Game/Menus/CockpitDraw.h"
#include "Game/Menus/ColourIconEntries.h"
#include "Game/Menus/ColourNameTable.h"
#include "Overlay/Hud/DrawLease.h"
#include "Overlay/Hud/PaletteNameRule.h"
#include "Overlay/Native/NativeDraw.h"
#include "Palette/PaletteChoice.h"
#include "Palette/PaletteLibrary.h"
#include "Palette/PaletteMemory.h"

#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

// Where the arcade version drew its colour bar, on the same 1280x720 screen.
constexpr float kDiscX = 16.0f;
constexpr float kDiscY = 102.0f;
constexpr float kDiscSize = 32.0f;
constexpr float kNameX = 54.0f;
constexpr float kNameCentreY = 127.0f;
constexpr float kGlyphWidth = 14.0f;
constexpr float kGlyphHeight = 16.0f;
constexpr float kGlyphPitch = 9.6f;

constexpr float kTitleX = 60.0f;
constexpr float kTitleCentreY = 111.0f;
constexpr float kTitlePixels = 15.0f;
constexpr float kShadow = 1.0f;

constexpr float kBarTop = 97.0f;
constexpr float kBarHeight = 42.0f;
constexpr float kBarSolid = 230.0f;
constexpr float kBarFade = 150.0f;
constexpr float kBarAfterText = 16.0f;
constexpr uint32_t kBarColour = 0xA0000000;

constexpr float kTopBelowNames = 0.2f;

constexpr float kVersionCentreY = 711.0f;
constexpr float kVersionPixels = 12.0f;

enum Layer
{
	Layer_Bar = 251,
	Layer_Disc,
	Layer_Shadow,
	Layer_Text,
};

constexpr int kSides = 2;
constexpr size_t kRgb = 3;
constexpr int kRgbaStride = 4;

constexpr uint32_t kText = 0xFFFFFFFF;
constexpr uint32_t kOutline = 0xD0000000;
constexpr uint32_t kOpaque = 0xFF000000;

void Outlined(const NativeDraw::Frame& frame, const char* text, float x, float centreY, float pixels)
{
	NativeDraw::Text(frame, text, x - 1.0f, centreY, pixels, kOutline);
	NativeDraw::Text(frame, text, x + 1.0f, centreY, pixels, kOutline);
	NativeDraw::Text(frame, text, x, centreY - 1.0f, pixels, kOutline);
	NativeDraw::Text(frame, text, x, centreY + 1.0f, pixels, kOutline);
	NativeDraw::Text(frame, text, x, centreY, pixels, kText);
}

uint32_t ColourOf(const uint8_t* rgb)
{
	return kOpaque | (rgb[0] << 16) | (rgb[1] << 8) | rgb[2];
}

struct Swatches
{
	uint8_t rgb[GameOffsets::kColourNameSwatches][kRgb];
};

struct Worn
{
	int character = -1;
	int colour = -1;
	std::string file;
	bool loaded = false;
	Swatches swatches = {};
};

Worn g_worn[kSides];
struct Piece
{
	Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
	QueuedSprite::Shape shape;
	Layer layer;
};

std::vector<Piece> g_pieces;
DrawLease g_lease;
DWORD g_shownAt = 0;
bool g_shown = false;

int Alpha()
{
	const DWORD now = GetTickCount();

	if (!g_shown)
		g_shownAt = now;

	g_shown = true;
	return PaletteNameRule::FadeIn(now - g_shownAt);
}

struct Bar
{
	int side;
	int alpha;

	float Left(float inset, float width) const
	{
		return side == 0 ? inset : NativeDraw::kReferenceWidth - inset - width;
	}

	uint32_t Tint(uint32_t colour) const
	{
		return PaletteNameRule::Faded(colour, alpha);
	}
};

bool ReadPalette(int side, int character, const char* file, uint8_t* out)
{
	uint8_t effects[PaletteMemory::kPaletteBytes] = {};

	if (file[0] != '\0')
		return PaletteLibrary::LoadWithEffects(character, file, out, effects);

	const uintptr_t owner = PaletteMemory::GetPlayerCurrentPalette(side);

	return owner != 0 && TryReadMemory(out,
		reinterpret_cast<const void*>(owner + GameOffsets::kPaletteOwnerColours), PaletteMemory::kPaletteBytes);
}

bool Load(int side, int character, const char* file, Swatches& out)
{
	int entries[GameOffsets::kColourNameSwatches] = {};
	uint8_t palette[PaletteMemory::kPaletteBytes] = {};

	if (!ColourIconEntries::Find(character, entries) || !ReadPalette(side, character, file, palette))
		return false;

	for (int i = 0; i < GameOffsets::kColourNameSwatches; ++i)
		memcpy(out.rgb[i], palette + entries[i] * kRgbaStride, kRgb);

	return true;
}

bool WornSwatches(int side, int character, int colour, const char* file, Swatches& out)
{
	Worn& worn = g_worn[side];

	const bool same = worn.character == character && worn.colour == colour && worn.file == file;
	const bool pending = !worn.loaded && file[0] == '\0';

	if (!same || pending)
	{
		worn.character = character;
		worn.colour = colour;
		worn.file = file;
		worn.loaded = Load(side, character, file, worn.swatches);
	}

	out = worn.swatches;
	return worn.loaded;
}

void ForgetWorn()
{
	for (Worn& worn : g_worn)
		worn.character = -1;

	g_shown = false;
}

void NamedSwatches(uint8_t* entry, Swatches& out)
{
	for (int i = 0; i < GameOffsets::kColourNameSwatches; ++i)
		memcpy(out.rgb[i], ColourNameTable::Swatch(entry, i), kRgb);
}

void Sprite(const Bar& bar, Layer layer, const GameArt::Sprite& sprite, float x, float y, float width, float height,
	uint32_t colour)
{
	GameArt::Area area = {};

	if (!GameArt::Locate(sprite, area))
		return;

	const uint32_t tint = bar.Tint(colour);
	g_pieces.push_back({ area.texture, { x, y, width, height, area.u0, area.v0, area.u1, area.v1, tint, tint }, layer });
}

void DrawDisc(const Bar& bar, const Swatches& swatches)
{
	const float x = bar.Left(kDiscX, kDiscSize);

	Sprite(bar, Layer_Disc, GameArt::kColourDisc, x, kDiscY, kDiscSize, kDiscSize, kText);

	for (int i = 0; i < GameOffsets::kColourNameSwatches; ++i)
		Sprite(bar, Layer_Text, GameArt::kColourSlices[i], x, kDiscY, kDiscSize, kDiscSize,
			ColourOf(swatches.rgb[i]));
}

float BarTextWidth(const char* text)
{
	return kGlyphPitch * static_cast<float>(strlen(text));
}

void DrawBarText(const Bar& bar, const char* text, float inset, float centreY)
{
	float x = bar.Left(inset, BarTextWidth(text));

	for (const char* letter = text; *letter != '\0'; ++letter, x += kGlyphPitch)
	{
		if (*letter <= GameArt::kBarGlyphFirst || *letter > GameArt::kBarGlyphLast)
			continue;

		Sprite(bar, Layer_Text, GameArt::BarGlyph(*letter), x, centreY - kGlyphHeight * 0.5f, kGlyphWidth,
			kGlyphHeight, kText);
	}
}

struct Title
{
	char text[GameOffsets::kCardTitleTextBytes] = {};
	SystemText::Image image = {};
	float width = 0.0f;
	float height = 0.0f;
};

bool ReadTitle(IDirect3DDevice9* device, const NativeDraw::Frame& frame, int side, Title& out)
{
	char worn[GameOffsets::kCardTitleTextBytes] = {};

	if (!PlayerTitle::Read(side, worn))
		return false;

	if (PaletteNameRule::BarText(worn, out.text, sizeof(out.text)))
	{
		out.width = BarTextWidth(out.text);
		return true;
	}

	out.text[0] = '\0';

	if (!SystemText::Render(device, worn, static_cast<int>(frame.S(kTitlePixels) + 0.5f), out.image,
			SystemText::kJapanese))
	{
		return false;
	}

	out.width = out.image.width / frame.scale;
	out.height = out.image.height / frame.scale;
	return true;
}

void TitleImage(const Bar& bar, Layer layer, const Title& title, float x, float y, uint32_t colour)
{
	const SystemText::Image& image = title.image;
	const uint32_t tint = bar.Tint(colour);

	g_pieces.push_back({ image.texture, { x, y, title.width, title.height, 0.0f, 0.0f, image.u, image.v, tint, tint },
		layer });
}

void DrawTitle(const Bar& bar, const Title& title)
{
	if (title.text[0] != '\0')
	{
		DrawBarText(bar, title.text, kTitleX, kTitleCentreY);
		return;
	}

	const float x = bar.Left(kTitleX, title.width);
	const float y = kTitleCentreY - title.height * 0.5f;

	TitleImage(bar, Layer_Shadow, title, x + kShadow, y + kShadow, kOutline);
	TitleImage(bar, Layer_Text, title, x, y, kText);
}

void Fill(float x, float width, uint32_t left, uint32_t right)
{
	g_pieces.push_back({ nullptr, { x, kBarTop, width, kBarHeight, 0.0f, 0.0f, 0.0f, 0.0f, left, right }, Layer_Bar });
}

void DrawBackground(const Bar& bar, float textEnd)
{
	const float solid = textEnd + kBarAfterText > kBarSolid ? textEnd + kBarAfterText : kBarSolid;
	const uint32_t dark = bar.Tint(kBarColour);
	const uint32_t clear = bar.Tint(0);
	const float edge = NativeDraw::kReferenceWidth - solid;

	if (bar.side == 0)
	{
		Fill(0.0f, solid, dark, dark);
		Fill(solid, kBarFade, dark, clear);
		return;
	}

	Fill(edge, solid, dark, dark);
	Fill(edge - kBarFade, kBarFade, clear, dark);
}

void DrawPaletteName(IDirect3DDevice9* device, const NativeDraw::Frame& frame, int side, int alpha)
{
	uint32_t selected = 0;
	const int character = GameState::GetLoadedCharacter(side);

	if (character < 0 ||
		!MemoryMap::ReadStructDword(MemoryMap::GetCharaSlot(side), GameOffsets::kPlayerDataSelectColour, selected))
	{
		return;
	}

	const int colour = static_cast<int>(selected & 0xFF);
	const char* const file = PaletteChoice::WornFile(side);
	uint8_t* const entry = ColourNameTable::Entry(character, colour);
	const bool named = entry != nullptr && file[0] == '\0';

	if (!named && file[0] == '\0' && !PaletteNameRule::IsCustomized(colour))
		return;

	char text[NativeDraw::kLineBytes] = {};
	PaletteNameRule::Compose(colour,
		named ? reinterpret_cast<const char*>(entry + GameOffsets::kColourNameText) : "", file, text, sizeof(text));

	const Bar bar = { side, alpha };
	Title title;
	const bool titled = ReadTitle(device, frame, side, title);
	const float titleEnd = titled ? kTitleX + title.width : 0.0f;
	const float nameEnd = kNameX + BarTextWidth(text);
	Swatches swatches = {};

	DrawBackground(bar, titleEnd > nameEnd ? titleEnd : nameEnd);

	if (named)
		NamedSwatches(entry, swatches);

	if (named || WornSwatches(side, character, colour, file, swatches))
		DrawDisc(bar, swatches);

	if (titled)
		DrawTitle(bar, title);

	DrawBarText(bar, text, kNameX, kNameCentreY);
}

class Drawer : public CockpitDraw::IDrawer
{
public:
	void Draw() override
	{
		if (!g_lease.Use())
			return;

		HudOpacity::Scope scope(HudLayers::Element_Battle);

		for (const Piece& piece : g_pieces)
			GameDraw::Sprite(piece.texture.Get(), piece.shape, piece.layer);
	}
};

Drawer g_drawer;

bool IsMenuOpen()
{
	uint32_t open = 0;

	return TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kBattlePauseActive)), open) &&
		open != 0;
}

void DrawVersion(const NativeDraw::Frame& frame, BalanceRules::Ruleset ruleset)
{
	const char* const name = BalanceRules::RulesetShortName(ruleset);

	Outlined(frame, name, NativeDraw::kCentre - NativeDraw::Width(frame, name, kVersionPixels) * 0.5f, kVersionCentreY,
		kVersionPixels);
}

}

bool MatchLabelsHud::Install()
{
	return CockpitDraw::Install(&g_drawer);
}

void MatchLabelsHud::Render(IDirect3DDevice9* device)
{
	const BalanceRules::Ruleset ruleset = BalanceRules::ActiveRuleset();
	const bool names = PaletteNameRule::Shows(g_modVals.paletteNames, ruleset);
	const bool version = g_modVals.versionName && ruleset != BalanceRules::Ruleset::Uni2;
	NativeDraw::Frame frame = {};

	if (SceneWatch::Current() != GameOffsets::kSceneBattle || !GameState::IsInMatch())
	{
		ForgetWorn();
		g_pieces.clear();
		g_lease.End();
		return;
	}

	g_pieces.clear();
	g_lease.End();

	if ((!names && !version) || BattleCockpit::IsHidden() || IsMenuOpen() || !NativeDraw::Begin(device, frame))
		return;

	if (version)
		DrawVersion(frame, ruleset);

	if (!names)
		return;

	const int alpha = Alpha();

	for (int side = 0; side < kSides; ++side)
		DrawPaletteName(device, frame, side, alpha);

	g_lease.Renew();
}

float MatchLabelsHud::PanelTop(float usual)
{
	return PaletteNameRule::Shows(g_modVals.paletteNames, BalanceRules::ActiveRuleset()) ? kTopBelowNames : usual;
}
