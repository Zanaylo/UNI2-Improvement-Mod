#pragma once

#include <string>

namespace CharaSlots
{
	// uni2.exe 1.40 to 1.43 builds its per-character static arrays with 0x27 entries (0.10 had 0x20),
	// and the select screen reads CSelAnim.ini sections 000 to 038.
	constexpr int kStockCount = 39;
	// The mission save buffer is 0x10000 bytes of 0x400 per character from block 4, so 60 is the most it can
	// hold, and CTutorialManager points a mission list at block n + 4 without checking n.
	constexpr int kWideCount = 60;

	constexpr int kRandom = 99;

	int Count();
	void Widen(int count);

	inline bool IsSlot(int number)
	{
		return number >= 0 && number < Count();
	}

	std::string FolderName(int number);
}
