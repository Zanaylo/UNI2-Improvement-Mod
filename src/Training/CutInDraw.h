#pragma once

namespace CutInDraw
{
	void Install();

	bool IsAvailable();
	bool IsHidden();
	bool IsHidingActive();
	void SetHidden(bool hidden);

	bool PlayerHidden(int player);
	void SetPlayerHidden(int player, bool hidden);
	bool HidesPortrait(int team);

	const char* StatusText();
}
