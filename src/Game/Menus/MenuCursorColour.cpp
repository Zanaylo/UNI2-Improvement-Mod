#include "Game/Menus/MenuCursorColour.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Menus/CursorTint.h"

#include <Windows.h>

namespace {

CursorTint g_tint;
bool g_playerTwo = false;

void PaintLoadedCursor()
{
	const uint8_t* const art = *reinterpret_cast<uint8_t* const*>(RvaToAddress(GameOffsets::kMenuCursorArt));
	void* const* const* const frames = art != nullptr
		? *reinterpret_cast<void* const* const* const*>(art + GameOffsets::kMenuCursorArtFrames)
		: nullptr;

	if (frames != nullptr)
		g_tint.Paint(frames[0], frames[1]);
}

}

void MenuCursorColour::Follow(bool playerTwo)
{
	if (playerTwo == g_playerTwo)
		return;

	g_playerTwo = playerTwo;

	__try
	{
		if (playerTwo)
			PaintLoadedCursor();
		else
			g_tint.Restore();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
}
