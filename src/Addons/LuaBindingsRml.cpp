#include "Addons/AddonPaths.h"
#include "Addons/LuaHost.h"
#include "Addons/LuaRml.h"
#include "Overlay/Rml/RmlHost.h"

#include <RmlUi/Core.h>

#include <string>

namespace {

int DocumentId(lua_State* L)
{
	return static_cast<int>(luaL_checkinteger(L, 1));
}

Rml::ElementDocument* DocumentArg(lua_State* L)
{
	return LuaRml::Find(LuaHost::InstanceOf(L), DocumentId(L));
}

Rml::Element* ElementArg(lua_State* L)
{
	return LuaRml::ElementOf(DocumentArg(L), luaL_optstring(L, 2, ""));
}

int PushResult(lua_State* L, bool ok)
{
	lua_pushboolean(L, ok ? 1 : 0);
	return 1;
}

int PushFailure(lua_State* L, const std::string& error)
{
	lua_pushnil(L);
	lua_pushstring(L, error.c_str());
	return 2;
}

int LuaRmlLoad(lua_State* L)
{
	std::string error;
	const int id = LuaRml::Load(LuaHost::InstanceOf(L), luaL_checkstring(L, 1), error);

	if (id == 0)
		return PushFailure(L, error);

	lua_pushinteger(L, id);
	return 1;
}

int LuaRmlLoadFont(lua_State* L)
{
	const LuaHost::Instance* const owner = LuaHost::InstanceOf(L);

	if (owner == nullptr)
		return PushResult(L, false);

	const std::string path = AddonPaths::Resolve(owner->folder, luaL_checkstring(L, 1));
	const char* const family = luaL_optstring(L, 2, "");
	return PushResult(L, RmlHost::LoadFont(path, family, lua_toboolean(L, 3) != 0));
}

int LuaRmlShow(lua_State* L)
{
	Rml::ElementDocument* const document = DocumentArg(L);

	if (document == nullptr)
		return PushResult(L, false);

	if (!lua_isnoneornil(L, 2))
		RmlHost::SetInteractive(document, lua_toboolean(L, 2) != 0);

	document->Show();
	return PushResult(L, true);
}

int LuaRmlHide(lua_State* L)
{
	Rml::ElementDocument* const document = DocumentArg(L);

	if (document == nullptr)
		return PushResult(L, false);

	document->Hide();
	return PushResult(L, true);
}

int LuaRmlIsVisible(lua_State* L)
{
	const Rml::ElementDocument* const document = DocumentArg(L);
	return PushResult(L, document != nullptr && document->IsVisible());
}

int LuaRmlSetInteractive(lua_State* L)
{
	Rml::ElementDocument* const document = DocumentArg(L);

	if (document == nullptr)
		return PushResult(L, false);

	RmlHost::SetInteractive(document, lua_toboolean(L, 2) != 0);
	return PushResult(L, true);
}

int LuaRmlClose(lua_State* L)
{
	LuaRml::Close(LuaHost::InstanceOf(L), DocumentId(L));
	return 0;
}

int LuaRmlReload(lua_State* L)
{
	std::string error;

	if (!LuaRml::Reload(LuaHost::InstanceOf(L), DocumentId(L), error))
		return PushFailure(L, error);

	return PushResult(L, true);
}

int LuaRmlOn(lua_State* L)
{
	const int id = DocumentId(L);
	const char* const element = luaL_checkstring(L, 2);
	const char* const type = luaL_checkstring(L, 3);
	luaL_checktype(L, 4, LUA_TFUNCTION);

	lua_pushvalue(L, 4);
	const int callbackRef = luaL_ref(L, LUA_REGISTRYINDEX);

	if (LuaRml::Listen(LuaHost::InstanceOf(L), id, element, type, callbackRef))
		return PushResult(L, true);

	luaL_unref(L, LUA_REGISTRYINDEX, callbackRef);
	return PushResult(L, false);
}

int LuaRmlSetText(lua_State* L)
{
	Rml::Element* const element = ElementArg(L);

	if (element == nullptr)
		return PushResult(L, false);

	element->SetInnerRML(Rml::StringUtilities::EncodeRml(luaL_checkstring(L, 3)));
	return PushResult(L, true);
}

int LuaRmlSetRml(lua_State* L)
{
	Rml::Element* const element = ElementArg(L);

	if (element == nullptr)
		return PushResult(L, false);

	element->SetInnerRML(luaL_checkstring(L, 3));
	return PushResult(L, true);
}

int LuaRmlSetAttribute(lua_State* L)
{
	Rml::Element* const element = ElementArg(L);

	if (element == nullptr)
		return PushResult(L, false);

	element->SetAttribute(luaL_checkstring(L, 3), Rml::String(luaL_checkstring(L, 4)));
	return PushResult(L, true);
}

int LuaRmlGetAttribute(lua_State* L)
{
	const Rml::Element* const element = ElementArg(L);
	const char* const name = luaL_checkstring(L, 3);

	if (element == nullptr || !element->HasAttribute(name))
	{
		lua_pushnil(L);
		return 1;
	}

	lua_pushstring(L, element->GetAttribute<Rml::String>(name, "").c_str());
	return 1;
}

int LuaRmlSetClass(lua_State* L)
{
	Rml::Element* const element = ElementArg(L);

	if (element == nullptr)
		return PushResult(L, false);

	element->SetClass(luaL_checkstring(L, 3), lua_toboolean(L, 4) != 0);
	return PushResult(L, true);
}

int LuaRmlSetProperty(lua_State* L)
{
	Rml::Element* const element = ElementArg(L);

	if (element == nullptr)
		return PushResult(L, false);

	return PushResult(L, element->SetProperty(luaL_checkstring(L, 3), luaL_checkstring(L, 4)));
}

int LuaRmlRemoveProperty(lua_State* L)
{
	Rml::Element* const element = ElementArg(L);

	if (element == nullptr)
		return PushResult(L, false);

	element->RemoveProperty(luaL_checkstring(L, 3));
	return PushResult(L, true);
}

int LuaRmlGetValue(lua_State* L)
{
	Rml::Element* const element = ElementArg(L);

	if (element == nullptr)
	{
		lua_pushnil(L);
		return 1;
	}

	const Rml::ElementFormControl* const control = rmlui_dynamic_cast<Rml::ElementFormControl*>(element);
	const Rml::String value = control != nullptr ? control->GetValue() : element->GetAttribute<Rml::String>("value", "");
	lua_pushstring(L, value.c_str());
	return 1;
}

int LuaRmlSetValue(lua_State* L)
{
	Rml::Element* const element = ElementArg(L);

	if (element == nullptr)
		return PushResult(L, false);

	const Rml::String value = luaL_checkstring(L, 3);
	Rml::ElementFormControl* const control = rmlui_dynamic_cast<Rml::ElementFormControl*>(element);

	if (control != nullptr)
		control->SetValue(value);
	else
		element->SetAttribute("value", value);

	return PushResult(L, true);
}

}

void LuaHost::RegisterRmlBindings(lua_State* L)
{
	static const luaL_Reg kRml[] = {
		{ "load", LuaRmlLoad },
		{ "load_font", LuaRmlLoadFont },
		{ "show", LuaRmlShow },
		{ "hide", LuaRmlHide },
		{ "is_visible", LuaRmlIsVisible },
		{ "set_interactive", LuaRmlSetInteractive },
		{ "close", LuaRmlClose },
		{ "reload", LuaRmlReload },
		{ "on", LuaRmlOn },
		{ "set_text", LuaRmlSetText },
		{ "set_rml", LuaRmlSetRml },
		{ "set_attribute", LuaRmlSetAttribute },
		{ "get_attribute", LuaRmlGetAttribute },
		{ "set_class", LuaRmlSetClass },
		{ "set_property", LuaRmlSetProperty },
		{ "remove_property", LuaRmlRemoveProperty },
		{ "get_value", LuaRmlGetValue },
		{ "set_value", LuaRmlSetValue },
		{ nullptr, nullptr }
	};

	lua_getglobal(L, "uni2");
	lua_newtable(L);
	luaL_setfuncs(L, kRml, 0);
	lua_setfield(L, -2, "rml");
	lua_pop(L, 1);
}
