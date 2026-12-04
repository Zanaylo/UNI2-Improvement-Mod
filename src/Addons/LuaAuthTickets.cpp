#include "Addons/LuaAuthTickets.h"

#include "Addons/AuthTicketLedger.h"
#include "Addons/LuaHost.h"
#include "Core/Formats/Hex.h"
#include "Core/logger.h"
#include "Network/Steam/SteamInterfaces.h"

#include <vector>

namespace {

AuthTicketLedger g_ledger;

}

bool LuaAuthTickets::Take(const LuaHost::Instance* owner, std::string& outHex, uint32_t& outHandle)
{
	outHex.clear();
	outHandle = SteamInterfaces::kNoAuthTicket;

	if (owner == nullptr)
		return false;

	std::vector<uint8_t> ticket;

	if (!SteamInterfaces::GetAuthSessionTicket(ticket, outHandle))
	{
		LOG("Addon %s: Steam gave no auth ticket", owner->id.c_str());
		return false;
	}

	g_ledger.Record(owner, outHandle);
	outHex = Hex::Encode(ticket);
	return true;
}

void LuaAuthTickets::Cancel(const LuaHost::Instance* owner, uint32_t handle)
{
	if (g_ledger.Release(owner, handle))
		SteamInterfaces::CancelAuthTicket(handle);
}

void LuaAuthTickets::CancelAll()
{
	for (const uint32_t handle : g_ledger.ReleaseAll())
		SteamInterfaces::CancelAuthTicket(handle);
}
