#include "Training/SaveStates/TakeoverSlots.h"

bool TakeoverSlots::CanSave(const TakeoverStatus& status)
{
	return CanLoad(status) && !status.standby;
}

bool TakeoverSlots::CanLoad(const TakeoverStatus& status)
{
	return status.active && !status.plus && !status.menuOpen;
}

bool TakeoverSlots::IsSlot(int slot)
{
	return slot >= 0 && slot < kCount;
}

bool TakeoverSlots::Store(int slot, const ReplaySnapshot& snapshot)
{
	if (!IsSlot(slot) || snapshot.data == nullptr || snapshot.size <= 0 || snapshot.size > kMostBytes)
		return false;

	const auto state = std::make_shared<State>();
	state->data.assign(snapshot.data, snapshot.data + snapshot.size);
	state->snapshot = snapshot;
	state->snapshot.data = state->data.data();
	state->snapshot.dataEnd = state->snapshot.data + snapshot.size;
	state->snapshot.dataCapacity = state->snapshot.dataEnd;

	m_slots[slot] = state;
	return true;
}

bool TakeoverSlots::Has(int slot) const
{
	return IsSlot(slot) && m_slots[slot] != nullptr;
}

unsigned TakeoverSlots::Mask() const
{
	unsigned mask = 0;

	for (int slot = 0; slot < kCount; ++slot)
	{
		if (Has(slot))
			mask |= 1u << slot;
	}

	return mask;
}

bool TakeoverSlots::IsEmpty() const
{
	return Mask() == 0 && m_restartPoint == nullptr;
}

void TakeoverSlots::Clear()
{
	for (auto& slot : m_slots)
		slot.reset();

	m_restartPoint.reset();
}

bool TakeoverSlots::RestartFrom(int slot)
{
	if (!Has(slot))
		return false;

	m_restartPoint = m_slots[slot];
	return true;
}

void TakeoverSlots::RestartFromStart()
{
	m_restartPoint.reset();
}

const ReplaySnapshot* TakeoverSlots::RestartPoint() const
{
	return m_restartPoint == nullptr ? nullptr : &m_restartPoint->snapshot;
}
