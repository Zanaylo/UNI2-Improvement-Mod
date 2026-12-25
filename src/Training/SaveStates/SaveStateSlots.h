#pragma once

namespace SaveStateSlots
{
	bool IsAvailable();

	bool HasSlot(int slot);
	int SelectedSlot();
	bool SelectSlot(int slot);

	bool SaveSlot(int slot);
	bool LoadSlot(int slot);
}
