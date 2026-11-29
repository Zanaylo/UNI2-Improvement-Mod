#include "Addons/LuaRml.h"

#include "Addons/AddonPaths.h"
#include "Addons/LuaHost.h"
#include "Core/FileSystem.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Overlay/Rml/RmlHost.h"
#include "Overlay/Rml/RmlSelector.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <mutex>
#include <vector>

namespace {

struct Binding
{
	std::string element;
	std::string type;
	int callbackRef = LUA_NOREF;
};

struct Document
{
	int id = 0;
	LuaHost::Instance* owner = nullptr;
	std::string path;
	Rml::ElementDocument* document = nullptr;
	std::vector<Binding> bindings;
};

struct Fired
{
	int document = 0;
	size_t binding = 0;
	std::string type;
	std::string target;
	std::string value;
};

std::vector<Document> g_documents;
std::mutex g_firedMutex;
std::vector<Fired> g_fired;
std::vector<Fired> g_delivering;
int g_nextId = 1;

class Listener final : public Rml::EventListener
{
public:
	Listener(int document, size_t binding) : m_document(document), m_binding(binding) {}

	void ProcessEvent(Rml::Event& event) override
	{
		const Rml::Element* const target = event.GetTargetElement();

		Fired fired;
		fired.document = m_document;
		fired.binding = m_binding;
		fired.type = event.GetType();
		fired.target = target != nullptr ? target->GetId() : std::string();
		fired.value = event.GetParameter<Rml::String>("value", "");

		std::lock_guard<std::mutex> lock(g_firedMutex);
		g_fired.push_back(std::move(fired));
	}

	void OnDetach(Rml::Element*) override
	{
		delete this;
	}

private:
	int m_document;
	size_t m_binding;
};

Document* FindEntry(int id)
{
	for (Document& entry : g_documents)
	{
		if (entry.id == id)
			return &entry;
	}

	return nullptr;
}

Document* FindOwned(const LuaHost::Instance* owner, int id)
{
	Document* const entry = FindEntry(id);
	return entry != nullptr && entry->owner == owner ? entry : nullptr;
}

bool Attach(const Document& entry, size_t index)
{
	const Binding& binding = entry.bindings[index];
	Rml::Element* const element = LuaRml::ElementOf(entry.document, binding.element);

	if (element == nullptr)
		return false;

	element->AddEventListener(binding.type, new Listener(entry.id, index));
	return true;
}

void Unload(Rml::ElementDocument* document)
{
	if (document == nullptr)
		return;

	document->Hide();
	document->Close();
}

Rml::ElementDocument* LoadFrom(const std::string& path, std::string& outError)
{
	Rml::Context* const context = RmlHost::Context();

	if (context == nullptr)
	{
		outError = RmlHost::StatusText();
		return nullptr;
	}

	Rml::ElementDocument* const document = context->LoadDocument(path);

	if (document == nullptr)
		outError = "the document could not be loaded, see the log for RmlUi's reason";

	return document;
}

void PushEvent(lua_State* L, const Fired& fired)
{
	lua_newtable(L);
	lua_pushstring(L, fired.type.c_str());
	lua_setfield(L, -2, "type");
	lua_pushstring(L, fired.target.c_str());
	lua_setfield(L, -2, "target");
	lua_pushstring(L, fired.value.c_str());
	lua_setfield(L, -2, "value");
}

void Dispatch(const Fired& fired)
{
	const Document* const entry = FindEntry(fired.document);

	if (entry == nullptr || fired.binding >= entry->bindings.size() || entry->owner->state == nullptr)
		return;

	const LuaHost::Instance* const owner = entry->owner;
	lua_State* const L = owner->state;
	lua_rawgeti(L, LUA_REGISTRYINDEX, entry->bindings[fired.binding].callbackRef);
	PushEvent(L, fired);

	if (lua_pcall(L, 1, 0, 0) != LUA_OK)
	{
		const char* const message = lua_tostring(L, -1);
		LOG_ERROR("Addon %s (rml): %s", owner->id.c_str(), message != nullptr ? message : "error");
		lua_pop(L, 1);
	}
}

void ReleaseRefs(Document& entry)
{
	if (entry.owner->state == nullptr)
		return;

	for (const Binding& binding : entry.bindings)
		luaL_unref(entry.owner->state, LUA_REGISTRYINDEX, binding.callbackRef);
}

}

int LuaRml::Load(LuaHost::Instance* owner, const std::string& path, std::string& outError)
{
	if (owner == nullptr)
	{
		outError = "no add-on owns this call";
		return 0;
	}

	const std::string full = AddonPaths::Resolve(owner->folder, path);
	const std::string url = AddonPaths::RmlUrl(GetModRootPath(), full);
	Rml::ElementDocument* const document = LoadFrom(url, outError);

	if (document == nullptr)
		return 0;

	Document entry;
	entry.id = g_nextId++;
	entry.owner = owner;
	entry.path = url;
	entry.document = document;
	g_documents.push_back(std::move(entry));

	LOG("Addon %s: RmlUi document %d from %s", owner->id.c_str(), g_documents.back().id, url.c_str());
	return g_documents.back().id;
}

bool LuaRml::Reload(const LuaHost::Instance* owner, int id, std::string& outError)
{
	Document* const entry = FindOwned(owner, id);

	if (entry == nullptr)
	{
		outError = "no such document";
		return false;
	}

	Rml::ElementDocument* const fresh = LoadFrom(entry->path, outError);

	if (fresh == nullptr)
		return false;

	const bool visible = entry->document != nullptr && entry->document->IsVisible();
	RmlHost::SetInteractive(fresh, RmlHost::IsInteractive(entry->document));
	Unload(entry->document);
	entry->document = fresh;

	for (size_t index = 0; index < entry->bindings.size(); ++index)
		Attach(*entry, index);

	if (visible)
		fresh->Show();

	return true;
}

void LuaRml::Close(const LuaHost::Instance* owner, int id)
{
	Document* const entry = FindOwned(owner, id);

	if (entry == nullptr)
		return;

	Unload(entry->document);
	ReleaseRefs(*entry);

	g_documents.erase(std::remove_if(g_documents.begin(), g_documents.end(),
		[id](const Document& candidate) { return candidate.id == id; }), g_documents.end());
}

Rml::Element* LuaRml::ElementOf(Rml::ElementDocument* document, const std::string& target)
{
	if (document == nullptr || target.empty())
		return document;

	if (RmlSelector::IsPlainId(target))
		return document->GetElementById(target);

	return document->QuerySelector(target);
}

Rml::ElementDocument* LuaRml::Find(const LuaHost::Instance* owner, int id)
{
	Document* const entry = FindOwned(owner, id);
	return entry != nullptr ? entry->document : nullptr;
}

bool LuaRml::Listen(const LuaHost::Instance* owner, int id, const std::string& element, const std::string& type,
	int callbackRef)
{
	Document* const entry = FindOwned(owner, id);

	if (entry == nullptr || type.empty())
		return false;

	entry->bindings.push_back({ element, type, callbackRef });

	if (Attach(*entry, entry->bindings.size() - 1))
		return true;

	entry->bindings.pop_back();
	return false;
}

void LuaRml::Deliver()
{
	{
		std::lock_guard<std::mutex> lock(g_firedMutex);

		if (g_fired.empty())
			return;

		g_delivering.swap(g_fired);
	}

	for (const Fired& fired : g_delivering)
		Dispatch(fired);

	g_delivering.clear();
}

void LuaRml::CloseAll()
{
	for (Document& entry : g_documents)
		Unload(entry.document);

	g_documents.clear();

	std::lock_guard<std::mutex> lock(g_firedMutex);
	g_fired.clear();
}
