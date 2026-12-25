#pragma once

#include "Game/Replays/ReplaySnapshot.h"
#include "Game/Replays/TakeoverStatus.h"

#include <cstdint>
#include <memory>
#include <vector>

class TakeoverSlots
{
public:
	static constexpr int kCount = 10;
	static constexpr int kMostBytes = 0x100000;

	static bool CanSave(const TakeoverStatus& status);
	static bool CanLoad(const TakeoverStatus& status);

	bool Store(int slot, const ReplaySnapshot& snapshot);
	bool Has(int slot) const;
	unsigned Mask() const;
	bool IsEmpty() const;
	void Clear();

	bool RestartFrom(int slot);
	void RestartFromStart();
	const ReplaySnapshot* RestartPoint() const;

private:
	struct State
	{
		std::vector<uint8_t> data;
		ReplaySnapshot snapshot;
	};

	static bool IsSlot(int slot);

	std::shared_ptr<const State> m_slots[kCount];
	std::shared_ptr<const State> m_restartPoint;
};
