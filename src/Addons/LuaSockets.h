#pragma once

#include <string>

namespace LuaHost
{
	struct Instance;
}

namespace LuaSockets
{
	int Open(LuaHost::Instance* owner, const std::string& url, int callbackRef, std::string& outError);
	bool Send(const LuaHost::Instance* owner, int id, std::string text);
	void Close(const LuaHost::Instance* owner, int id);

	bool HasActive();
	void Deliver();
	void CloseAll();
}
