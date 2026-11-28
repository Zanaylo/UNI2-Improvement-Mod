#include "Overlay/Framework/DropRouter.h"

#include "Core/Text/Language.h"
#include "Core/logger.h"
#include "Overlay/Framework/FileDrop.h"
#include "Overlay/Hud/Toast.h"

#include <Windows.h>

namespace {

struct Entry
{
	DropRouting::Consumer consumer;
	DropRouter::Handler handler;
	bool active;
};

std::vector<Entry> g_entries;
int g_activeCount = 0;

Entry* Find(const std::string& id)
{
	for (Entry& entry : g_entries)
	{
		if (entry.consumer.id == id)
			return &entry;
	}

	return nullptr;
}

void Recount()
{
	g_activeCount = 0;

	for (const Entry& entry : g_entries)
		g_activeCount += entry.active ? 1 : 0;

	FileDrop::Accept(g_activeCount > 0);
}

std::vector<DropRouting::Consumer> ActiveConsumers()
{
	std::vector<DropRouting::Consumer> active;

	for (const Entry& entry : g_entries)
	{
		if (entry.active)
			active.push_back(entry.consumer);
	}

	return active;
}

std::vector<DropRouting::Item> Describe(const std::vector<std::string>& paths)
{
	std::vector<DropRouting::Item> items;
	items.reserve(paths.size());

	for (const std::string& path : paths)
	{
		const DWORD attributes = GetFileAttributesA(path.c_str());
		const bool folder = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		items.push_back({ path, folder });
	}

	return items;
}

void ReportUnclaimed(const std::vector<std::string>& unclaimed)
{
	if (unclaimed.empty())
		return;

	const size_t slash = unclaimed.front().find_last_of("\\/");
	const std::string name = slash == std::string::npos ? unclaimed.front() : unclaimed.front().substr(slash + 1);

	LOG("DropRouter: %d dropped item(s) had no taker, first %s", static_cast<int>(unclaimed.size()), name.c_str());
	Toast::Show(ToastKind::Warning, Tr("Nothing here takes that file"),
		"Open the window that uses %s, then drop it again.", name.c_str());
}

}

void DropRouter::Register(const DropRouting::Consumer& consumer, Handler handler)
{
	Entry* const existing = Find(consumer.id);

	if (existing != nullptr)
	{
		existing->consumer = consumer;
		existing->handler = std::move(handler);
		return;
	}

	g_entries.push_back({ consumer, std::move(handler), false });
}

void DropRouter::Unregister(const std::string& id)
{
	for (size_t i = 0; i < g_entries.size(); ++i)
	{
		if (g_entries[i].consumer.id != id)
			continue;

		g_entries.erase(g_entries.begin() + static_cast<std::ptrdiff_t>(i));
		Recount();
		return;
	}
}

void DropRouter::SetActive(const std::string& id, bool active)
{
	Entry* const entry = Find(id);

	if (entry == nullptr || entry->active == active)
		return;

	entry->active = active;
	Recount();
}

void DropRouter::Dispatch()
{
	if (g_activeCount == 0)
		return;

	std::vector<std::string> dropped;

	if (!FileDrop::Take(dropped))
		return;

	std::vector<std::string> unclaimed;
	const std::vector<DropRouting::Delivery> deliveries =
		DropRouting::Route(ActiveConsumers(), Describe(dropped), unclaimed);

	for (const DropRouting::Delivery& delivery : deliveries)
	{
		Entry* const entry = Find(delivery.consumer);

		if (entry != nullptr && entry->handler)
			entry->handler(delivery.paths);
	}

	ReportUnclaimed(unclaimed);
}
