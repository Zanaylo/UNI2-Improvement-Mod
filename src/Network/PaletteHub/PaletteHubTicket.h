#pragma once

#include "Network/Steam/SteamInterfaces.h"

#include <cstdint>
#include <vector>

class PaletteHubTicket
{
public:
	~PaletteHubTicket();

	bool Take(std::vector<uint8_t>& out);
	void CancelWhenIdle(bool jobBusy);

private:
	uint32_t m_handle = SteamInterfaces::kNoAuthTicket;
};
