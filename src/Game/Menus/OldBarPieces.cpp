#include "Game/Menus/OldBarPieces.h"

#include "Core/logger.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Menus/OldBarPiecesRule.h"
#include "Hooks/GameHook.h"

namespace {

typedef void(__fastcall* DrawPieceFn)(void* part, void* unused, int texture, int x, int y, int u, int v, int width,
	int height, int layer);

GameHook<DrawPieceFn> g_upperHook("CockpitDrawPiece");
GameHook<DrawPieceFn> g_energyHook("CockpitDrawEnergyPiece");

template <GameHook<DrawPieceFn>& Hook>
void __fastcall HookedDrawPiece(void* part, void* unused, int texture, int x, int y, int u, int v, int width,
	int height, int layer)
{
	const OldBarPiecesRule::Piece piece = OldBarPiecesRule::Place({ texture, x, y, u, v, width, height });

	Hook.Original()(part, unused, piece.texture, piece.x, piece.y, piece.u, piece.v, piece.width, piece.height, layer);
}

template <GameHook<DrawPieceFn>& Hook>
bool Switch(uintptr_t target, bool active)
{
	if (Hook.IsLive())
		return Hook.SetEnabled(active);

	return !active || Hook.InstallRva(target, &HookedDrawPiece<Hook>);
}

}

void OldBarPieces::SetOldFrame(bool oldFrame)
{
	if (!oldFrame && !g_upperHook.IsLive() && !g_energyHook.IsLive())
		return;

	const bool upper = Switch<g_upperHook>(GameOffsets::kFnCockpitDrawPiece, oldFrame);
	const bool energy = Switch<g_energyHook>(GameOffsets::kFnCockpitDrawEnergyPiece, oldFrame);

	LOG("OldBarPieces: %s frame, %s", oldFrame ? "UNI1" : "UNI2", upper && energy ? "applied" : "could not be applied");
}
