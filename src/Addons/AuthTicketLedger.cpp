#include "Addons/AuthTicketLedger.h"

#include <algorithm>

void AuthTicketLedger::Record(const void* owner, uint32_t handle)
{
	m_tickets.emplace_back(owner, handle);
}

bool AuthTicketLedger::Release(const void* owner, uint32_t handle)
{
	const auto found = std::find(m_tickets.begin(), m_tickets.end(), std::make_pair(owner, handle));

	if (found == m_tickets.end())
		return false;

	m_tickets.erase(found);
	return true;
}

std::vector<uint32_t> AuthTicketLedger::ReleaseAll()
{
	std::vector<uint32_t> handles;
	handles.reserve(m_tickets.size());

	for (const auto& ticket : m_tickets)
		handles.push_back(ticket.second);

	m_tickets.clear();
	return handles;
}
