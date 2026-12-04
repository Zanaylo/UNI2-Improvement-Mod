#pragma once

#include <cstdint>
#include <utility>
#include <vector>

class AuthTicketLedger
{
public:
	void Record(const void* owner, uint32_t handle);
	bool Release(const void* owner, uint32_t handle);
	std::vector<uint32_t> ReleaseAll();

private:
	std::vector<std::pair<const void*, uint32_t>> m_tickets;
};
