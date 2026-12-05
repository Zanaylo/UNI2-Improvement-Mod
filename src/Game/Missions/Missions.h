#pragma once

#include "Game/Missions/MissionCatalog.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

class FileIndex;

namespace Missions
{
	bool Add(const MissionSpec& spec, std::string& outError);
	bool Remove(const std::string& addon, const std::string& id);
	int RemoveAddon(const std::string& addon);
	void Clear();

	uint8_t Cleared(const std::string& addon, const std::string& id);
	std::vector<MissionSpec> Of(const std::string& addon);

	bool ClearedAt(int character, int slot, uint8_t& outValue);
	bool StoreAt(int character, int slot, uint8_t value);
	bool OverlayCleared(int character, uint8_t* block, size_t blockBytes);

	void Layer(FileIndex& into);
	void OnFrame();

	const char* StatusText();
}
