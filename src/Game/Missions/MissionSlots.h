#pragma once

#include "Game/Missions/MissionProgress.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

class MissionSlots
{
public:
	struct Owner
	{
		std::string addon;
		std::string id;
	};

	void Assign(int character, int slot, const std::string& addon, const std::string& id);
	const Owner* Find(int character, int slot) const;
	bool Serves(int character) const;
	int Count() const;
	void Overlay(int character, const MissionProgress& progress, uint8_t* block, size_t blockBytes) const;

private:
	std::map<std::pair<int, int>, Owner> m_owners;
};
