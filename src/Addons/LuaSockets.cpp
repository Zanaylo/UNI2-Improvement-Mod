#include "Addons/LuaSockets.h"

#include "Addons/LuaHost.h"
#include "Core/logger.h"
#include "Web/WebSocketClient.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace {

struct Socket
{
	int id = 0;
	LuaHost::Instance* owner = nullptr;
	std::shared_ptr<WebSocket::Connection> connection;
	int callbackRef = LUA_NOREF;
};

std::vector<Socket> g_sockets;
std::vector<int> g_deliverOrder;
std::vector<WebSocket::Event> g_events;
int g_nextId = 1;

Socket* Find(int id)
{
	for (Socket& socket : g_sockets)
	{
		if (socket.id == id)
			return &socket;
	}

	return nullptr;
}

Socket* FindOwned(const LuaHost::Instance* owner, int id)
{
	Socket* const socket = Find(id);
	return socket != nullptr && socket->owner == owner ? socket : nullptr;
}

void Forget(int id)
{
	Socket* const socket = Find(id);

	if (socket == nullptr)
		return;

	socket->connection->Close();

	if (socket->owner->state != nullptr)
		luaL_unref(socket->owner->state, LUA_REGISTRYINDEX, socket->callbackRef);

	g_sockets.erase(std::remove_if(g_sockets.begin(), g_sockets.end(),
		[id](const Socket& entry) { return entry.id == id; }), g_sockets.end());
}

const char* KindName(WebSocket::EventKind kind)
{
	switch (kind)
	{
	case WebSocket::EventKind::Open:
		return "open";
	case WebSocket::EventKind::Message:
		return "message";
	default:
		return "closed";
	}
}

void PushEvent(lua_State* L, const WebSocket::Event& event)
{
	lua_newtable(L);
	lua_pushstring(L, KindName(event.kind));
	lua_setfield(L, -2, "type");

	if (event.kind == WebSocket::EventKind::Message)
	{
		lua_pushlstring(L, event.text.data(), event.text.size());
		lua_setfield(L, -2, "data");
		return;
	}

	if (event.kind != WebSocket::EventKind::Closed)
		return;

	lua_pushinteger(L, event.code);
	lua_setfield(L, -2, "code");
	lua_pushlstring(L, event.text.data(), event.text.size());
	lua_setfield(L, -2, "reason");
}

void Dispatch(int id, const WebSocket::Event& event)
{
	Socket* const socket = Find(id);

	if (socket == nullptr || socket->owner->state == nullptr)
		return;

	LuaHost::Instance* const owner = socket->owner;
	lua_State* const L = owner->state;
	lua_rawgeti(L, LUA_REGISTRYINDEX, socket->callbackRef);
	PushEvent(L, event);

	if (lua_pcall(L, 1, 0, 0) != LUA_OK)
	{
		const char* const message = lua_tostring(L, -1);
		LOG_ERROR("Addon %s (ws): %s", owner->id.c_str(), message != nullptr ? message : "error");
		lua_pop(L, 1);
	}
}

}

int LuaSockets::Open(LuaHost::Instance* owner, const std::string& url, int callbackRef, std::string& outError)
{
	if (owner == nullptr)
	{
		outError = "no add-on owns this call";
		return 0;
	}

	std::shared_ptr<WebSocket::Connection> connection = WebSocket::Connection::Open(url, outError);

	if (connection == nullptr)
		return 0;

	const int id = g_nextId++;
	g_sockets.push_back({ id, owner, std::move(connection), callbackRef });
	LuaHost::EnsureBackgroundPump();
	LOG("Addon %s: WebSocket %d opening %s", owner->id.c_str(), id, url.c_str());
	return id;
}

bool LuaSockets::Send(const LuaHost::Instance* owner, int id, std::string text)
{
	Socket* const socket = FindOwned(owner, id);

	if (socket == nullptr)
		return false;

	socket->connection->Send(std::move(text));
	return true;
}

void LuaSockets::Close(const LuaHost::Instance* owner, int id)
{
	if (FindOwned(owner, id) == nullptr)
		return;

	Forget(id);
}

bool LuaSockets::HasActive()
{
	return !g_sockets.empty();
}

void LuaSockets::Deliver()
{
	if (g_sockets.empty())
		return;

	g_deliverOrder.clear();

	for (const Socket& socket : g_sockets)
		g_deliverOrder.push_back(socket.id);

	for (const int id : g_deliverOrder)
	{
		Socket* const socket = Find(id);

		if (socket == nullptr)
			continue;

		socket->connection->TakeEvents(g_events);

		for (const WebSocket::Event& event : g_events)
		{
			Dispatch(id, event);

			if (event.kind == WebSocket::EventKind::Closed)
			{
				Forget(id);
				break;
			}
		}
	}
}

void LuaSockets::CloseAll()
{
	for (Socket& socket : g_sockets)
		socket.connection->Close();

	g_sockets.clear();
}
