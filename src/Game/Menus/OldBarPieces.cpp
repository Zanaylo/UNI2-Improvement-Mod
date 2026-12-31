#include "Game/Menus/OldBarPieces.h"

#include "Core/logger.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Menus/OldBarPiecesRule.h"
#include "Hooks/GameHook.h"

#include <cstdint>

namespace {

typedef void(__fastcall* DrawPieceFn)(void* part, void* unused, int texture, int x, int y, int u, int v, int width,
	int height, int layer);
typedef void(__fastcall* DrawColoredPieceFn)(void* part, void* unused, int texture, int x, int y, int u, int v,
	int width, int height, uint32_t color, int layer);
typedef void(__fastcall* DrawBulletsFn)(uint8_t* gauge);

GameHook<DrawPieceFn> g_upperHook("CockpitDrawPiece");
GameHook<DrawPieceFn> g_energyHook("CockpitDrawEnergyPiece");
GameHook<DrawColoredPieceFn> g_coloredHook("CockpitDrawColoredPiece");
GameHook<DrawBulletsFn> g_bulletsHook("CockpitDrawBullets");

template <GameHook<DrawPieceFn>& Hook>
void __fastcall HookedDrawPiece(void* part, void* unused, int texture, int x, int y, int u, int v, int width,
	int height, int layer)
{
	const OldBarPiecesRule::Piece piece = OldBarPiecesRule::Place({ texture, x, y, u, v, width, height });

	Hook.Original()(part, unused, piece.texture, piece.x, piece.y, piece.u, piece.v, piece.width, piece.height, layer);
}

void __fastcall HookedDrawColoredPiece(void* part, void* unused, int texture, int x, int y, int u, int v, int width,
	int height, uint32_t color, int layer)
{
	const OldBarPiecesRule::Piece piece = OldBarPiecesRule::Place({ texture, x, y, u, v, width, height });

	g_coloredHook.Original()(part, unused, piece.texture, piece.x, piece.y, piece.u, piece.v, piece.width,
		piece.height, color, layer);
}

void __fastcall HookedDrawBullets(uint8_t* gauge)
{
	int& offsetY = *reinterpret_cast<int*>(gauge + GameOffsets::kBulletGaugeOffsetY);
	const int gameOffsetY = offsetY;

	offsetY = OldBarPiecesRule::PlaceBullets(gameOffsetY);
	g_bulletsHook.Original()(gauge);
	offsetY = gameOffsetY;
}

template <typename Function>
bool Switch(GameHook<Function>& hook, uintptr_t target, Function handler, bool active)
{
	if (hook.IsLive())
		return hook.SetEnabled(active);

	return !active || hook.InstallRva(target, handler);
}

}

void OldBarPieces::SetOldFrame(bool oldFrame)
{
	if (!oldFrame && !g_upperHook.IsLive() && !g_energyHook.IsLive() && !g_coloredHook.IsLive() &&
		!g_bulletsHook.IsLive())
		return;

	const bool upper = Switch<DrawPieceFn>(g_upperHook, GameOffsets::kFnCockpitDrawPiece,
		&HookedDrawPiece<g_upperHook>, oldFrame);
	const bool energy = Switch<DrawPieceFn>(g_energyHook, GameOffsets::kFnCockpitDrawEnergyPiece,
		&HookedDrawPiece<g_energyHook>, oldFrame);
	const bool colored = Switch<DrawColoredPieceFn>(g_coloredHook, GameOffsets::kFnCockpitDrawColoredPiece,
		&HookedDrawColoredPiece, oldFrame);
	const bool bullets = Switch<DrawBulletsFn>(g_bulletsHook, GameOffsets::kFnBulletGaugeDraw,
		&HookedDrawBullets, oldFrame);

	LOG("OldBarPieces: %s frame, %s", oldFrame ? "UNI1" : "UNI2",
		upper && energy && colored && bullets ? "applied" : "could not be applied");
}
