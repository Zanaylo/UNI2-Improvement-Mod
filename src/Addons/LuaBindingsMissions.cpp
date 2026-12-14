#include "Addons/AddonPaths.h"
#include "Addons/LuaHost.h"
#include "Game/Missions/MissionScript.h"
#include "Game/Missions/Missions.h"

#include <string>
#include <vector>

namespace {

constexpr int kSpecArgument = 1;

std::string StringField(lua_State* L, const char* key)
{
	lua_getfield(L, kSpecArgument, key);
	const char* const text = lua_isstring(L, -1) ? lua_tostring(L, -1) : nullptr;
	std::string out = text != nullptr ? text : "";
	lua_pop(L, 1);
	return out;
}

int IntegerField(lua_State* L, const char* key, int fallback)
{
	lua_getfield(L, kSpecArgument, key);
	const int out = lua_isinteger(L, -1) ? static_cast<int>(lua_tointeger(L, -1)) : fallback;
	lua_pop(L, 1);
	return out;
}

std::vector<std::string> StringList(lua_State* L, const char* key)
{
	std::vector<std::string> out;
	lua_getfield(L, kSpecArgument, key);

	if (lua_istable(L, -1))
	{
		const lua_Integer count = luaL_len(L, -1);

		for (lua_Integer i = 1; i <= count; ++i)
		{
			lua_rawgeti(L, -1, i);
			out.push_back(lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1);
	return out;
}

int PushFailure(lua_State* L, const std::string& why)
{
	lua_pushnil(L);
	lua_pushstring(L, why.c_str());
	return 2;
}

MissionSpec SpecFrom(lua_State* L, const LuaHost::Instance& owner)
{
	MissionSpec spec;
	spec.addon = owner.id;
	spec.id = StringField(L, "id");
	spec.character = IntegerField(L, "character", -1);
	spec.title = StringField(L, "title");
	spec.explanation = StringField(L, "explanation");
	spec.recipe = StringList(L, "recipe");
	spec.position = StringField(L, "position");
	spec.dummy = StringField(L, "dummy");
	spec.gauge = StringField(L, "gauge");
	spec.category = StringField(L, "category");
	spec.categoryExplanation = StringField(L, "category_explanation");

	lua_getfield(L, kSpecArgument, "overrides");

	if (lua_istable(L, -1))
	{
		size_t keyCount = 0;
		const char* const* const keys = MissionScript::OverrideKeys(keyCount);

		for (size_t i = 0; i < keyCount; ++i)
		{
			lua_getfield(L, -1, keys[i]);

			if (lua_isinteger(L, -1))
				spec.overrides.emplace_back(keys[i], static_cast<int>(lua_tointeger(L, -1)));

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1);

	const std::string demo = StringField(L, "demo");
	spec.demo = demo.empty() ? demo : AddonPaths::Resolve(owner.folder, demo);
	return spec;
}

int LuaMissionsAdd(lua_State* L)
{
	luaL_checktype(L, kSpecArgument, LUA_TTABLE);
	const LuaHost::Instance* const owner = LuaHost::InstanceOf(L);

	if (owner == nullptr)
		return PushFailure(L, "add-on not found");

	std::string error;

	if (!Missions::Add(SpecFrom(L, *owner), error))
		return PushFailure(L, error);

	lua_pushboolean(L, 1);
	return 1;
}

int LuaMissionsRemove(lua_State* L)
{
	const char* const id = luaL_checkstring(L, 1);
	const LuaHost::Instance* const owner = LuaHost::InstanceOf(L);
	lua_pushboolean(L, owner != nullptr && Missions::Remove(owner->id, id) ? 1 : 0);
	return 1;
}

int LuaMissionsClear(lua_State* L)
{
	const LuaHost::Instance* const owner = LuaHost::InstanceOf(L);
	lua_pushinteger(L, owner != nullptr ? Missions::RemoveAddon(owner->id) : 0);
	return 1;
}

int LuaMissionsCleared(lua_State* L)
{
	const char* const id = luaL_checkstring(L, 1);
	const LuaHost::Instance* const owner = LuaHost::InstanceOf(L);
	lua_pushboolean(L, owner != nullptr && Missions::Cleared(owner->id, id) != 0 ? 1 : 0);
	return 1;
}

int LuaMissionsList(lua_State* L)
{
	const LuaHost::Instance* const owner = LuaHost::InstanceOf(L);
	const std::vector<MissionSpec> missions = owner != nullptr ? Missions::Of(owner->id) : std::vector<MissionSpec>();

	lua_createtable(L, static_cast<int>(missions.size()), 0);

	for (size_t i = 0; i < missions.size(); ++i)
	{
		const MissionSpec& mission = missions[i];
		lua_createtable(L, 0, 5);
		lua_pushstring(L, mission.id.c_str());
		lua_setfield(L, -2, "id");
		lua_pushinteger(L, mission.character);
		lua_setfield(L, -2, "character");
		lua_pushstring(L, mission.title.c_str());
		lua_setfield(L, -2, "title");
		lua_pushstring(L, mission.category.c_str());
		lua_setfield(L, -2, "category");
		lua_pushboolean(L, Missions::Cleared(mission.addon, mission.id) != 0 ? 1 : 0);
		lua_setfield(L, -2, "cleared");
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}

	return 1;
}

}

void LuaHost::RegisterMissionBindings(lua_State* L)
{
	static const luaL_Reg kMissions[] = {
		{ "add", LuaMissionsAdd },
		{ "remove", LuaMissionsRemove },
		{ "clear", LuaMissionsClear },
		{ "cleared", LuaMissionsCleared },
		{ "list", LuaMissionsList },
		{ nullptr, nullptr }
	};

	lua_getglobal(L, "uni2");
	lua_newtable(L);
	luaL_setfuncs(L, kMissions, 0);
	lua_setfield(L, -2, "missions");
	lua_pop(L, 1);
}
