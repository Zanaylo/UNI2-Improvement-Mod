#include "Addons/LuaHost.h"
#include "Addons/LuaSockets.h"

#include <string>

namespace {

int LuaWsConnect(lua_State* L)
{
	const char* const url = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TFUNCTION);

	lua_pushvalue(L, 2);
	const int callbackRef = luaL_ref(L, LUA_REGISTRYINDEX);

	std::string error;
	const int id = LuaSockets::Open(LuaHost::InstanceOf(L), url, callbackRef, error);

	if (id != 0)
	{
		lua_pushinteger(L, id);
		return 1;
	}

	luaL_unref(L, LUA_REGISTRYINDEX, callbackRef);
	lua_pushnil(L);
	lua_pushstring(L, error.c_str());
	return 2;
}

int LuaWsSend(lua_State* L)
{
	const int id = static_cast<int>(luaL_checkinteger(L, 1));
	size_t length = 0;
	const char* const text = luaL_checklstring(L, 2, &length);
	lua_pushboolean(L, LuaSockets::Send(LuaHost::InstanceOf(L), id, std::string(text, length)) ? 1 : 0);
	return 1;
}

int LuaWsClose(lua_State* L)
{
	LuaSockets::Close(LuaHost::InstanceOf(L), static_cast<int>(luaL_checkinteger(L, 1)));
	return 0;
}

}

void LuaHost::RegisterSocketBindings(lua_State* L)
{
	static const luaL_Reg kWs[] = {
		{ "connect", LuaWsConnect },
		{ "send", LuaWsSend },
		{ "close", LuaWsClose },
		{ nullptr, nullptr }
	};

	lua_getglobal(L, "uni2");
	lua_newtable(L);
	luaL_setfuncs(L, kWs, 0);
	lua_setfield(L, -2, "ws");
	lua_pop(L, 1);
}
