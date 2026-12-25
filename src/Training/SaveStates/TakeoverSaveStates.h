#pragma once

namespace TakeoverSaveStates
{
	bool Install();
	bool IsAvailable();
	bool CanSave();

	void OnGameTick();

	bool HasSlot(int slot);
	int SelectedSlot();
	bool SelectSlot(int slot);

	bool SaveSlot(int slot);
	bool LoadSlot(int slot);
	bool RestartFromStart();
}
