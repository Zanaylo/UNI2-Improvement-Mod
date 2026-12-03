#pragma once

namespace CharacterDraw
{
	void Install();
	void SyncHook();

	bool IsAvailable();
	bool IsHidden();
	void SetHidden(bool hidden);
	void Toggle();

	bool PlayerHidden(int player);
	void SetPlayerHidden(int player, bool hidden);

	bool EffectsHidden();
	void SetEffectsHidden(bool hidden);
	bool EffectsPlayerHidden(int player);
	void SetEffectsPlayerHidden(int player, bool hidden);

	const char* StatusText();
}
