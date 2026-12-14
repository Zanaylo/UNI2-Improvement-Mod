#include "Network/PaletteHub/PaletteHubTicket.h"

#include "Network/PaletteHub/PaletteHubSession.h"
#include "Network/Steam/SteamInterfaces.h"

PaletteHubTicket::~PaletteHubTicket()
{
	CancelWhenIdle(false);
}

bool PaletteHubTicket::Take(std::vector<uint8_t>& out)
{
	out.clear();

	if (PaletteHubSession::IsValid())
		return true;

	CancelWhenIdle(false);
	return SteamInterfaces::GetAuthSessionTicket(out, m_handle);
}

void PaletteHubTicket::CancelWhenIdle(bool jobBusy)
{
	if (m_handle == SteamInterfaces::kNoAuthTicket || jobBusy)
		return;

	SteamInterfaces::CancelAuthTicket(m_handle);
	m_handle = SteamInterfaces::kNoAuthTicket;
}
