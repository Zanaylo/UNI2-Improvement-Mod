#pragma once

#include <string>

namespace LuaHost
{
	struct Instance;
}

namespace Rml
{
	class Element;
	class ElementDocument;
}

namespace LuaRml
{
	int Load(LuaHost::Instance* owner, const std::string& path, std::string& outError);
	bool Reload(const LuaHost::Instance* owner, int id, std::string& outError);
	void Close(const LuaHost::Instance* owner, int id);
	Rml::ElementDocument* Find(const LuaHost::Instance* owner, int id);
	Rml::Element* ElementOf(Rml::ElementDocument* document, const std::string& target);

	bool Listen(const LuaHost::Instance* owner, int id, const std::string& element, const std::string& type,
		int callbackRef);

	void Deliver();
	void CloseAll();
}
