#pragma once

#include <cstdint>
#include <string>

namespace LuaHost
{
	struct Instance;
}

namespace LuaAuthTickets
{
	bool Take(const LuaHost::Instance* owner, std::string& outHex, uint32_t& outHandle);
	void Cancel(const LuaHost::Instance* owner, uint32_t handle);
	void CancelAll();
}
