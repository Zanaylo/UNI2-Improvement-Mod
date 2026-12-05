#include "Game/Missions/MissionSlots.h"

#include <climits>

void MissionSlots::Assign(int character, int slot, const std::string& addon, const std::string& id)
{
	m_owners[{ character, slot }] = { addon, id };
}

const MissionSlots::Owner* MissionSlots::Find(int character, int slot) const
{
	const auto found = m_owners.find({ character, slot });
	return found != m_owners.end() ? &found->second : nullptr;
}

bool MissionSlots::Serves(int character) const
{
	const auto first = m_owners.lower_bound({ character, INT_MIN });
	return first != m_owners.end() && first->first.first == character;
}

int MissionSlots::Count() const
{
	return static_cast<int>(m_owners.size());
}

void MissionSlots::Overlay(int character, const MissionProgress& progress, uint8_t* block, size_t blockBytes) const
{
	for (auto it = m_owners.lower_bound({ character, INT_MIN }); it != m_owners.end() && it->first.first == character; ++it)
	{
		const int slot = it->first.second;

		if (slot < 0 || static_cast<size_t>(slot) >= blockBytes)
			continue;

		block[slot] = progress.Get(it->second.addon, it->second.id);
	}
}
