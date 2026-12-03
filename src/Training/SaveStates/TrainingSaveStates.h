#pragma once

namespace TrainingSaveStates
{
	constexpr int kSlotCount = 10;

	bool Install();
	bool IsAvailable();

	void OnFrame();
	void SyncMatch();

	bool HasSlot(int slot);
	int SelectedSlot();

	bool SelectSlot(int slot);
	bool RequestSave();
	bool RequestLoad();

	bool SaveSlotDirect(int slot);
	bool LoadSlotDirect(int slot);
}
