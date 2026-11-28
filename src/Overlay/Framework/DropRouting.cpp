#include "Overlay/Framework/DropRouting.h"

#include <cctype>

namespace {

constexpr const char* kAnyFile = "*";

const DropRouting::Consumer* Owner(const std::vector<DropRouting::Consumer>& active,
	const DropRouting::Item& item)
{
	const DropRouting::Consumer* best = nullptr;

	for (const DropRouting::Consumer& consumer : active)
	{
		if (!DropRouting::Accepts(consumer, item))
			continue;

		if (best == nullptr || consumer.priority > best->priority)
			best = &consumer;
	}

	return best;
}

DropRouting::Delivery& DeliveryFor(std::vector<DropRouting::Delivery>& deliveries, const std::string& id)
{
	for (DropRouting::Delivery& delivery : deliveries)
	{
		if (delivery.consumer == id)
			return delivery;
	}

	deliveries.push_back({ id, {} });
	return deliveries.back();
}

}

std::string DropRouting::ExtensionOf(const std::string& path)
{
	const size_t slash = path.find_last_of("\\/");
	const size_t dot = path.find_last_of('.');

	if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
		return std::string();

	std::string extension = path.substr(dot + 1);

	for (char& c : extension)
		c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

	return extension;
}

bool DropRouting::Accepts(const Consumer& consumer, const Item& item)
{
	if (item.folder)
		return consumer.takesFolders;

	const std::string extension = ExtensionOf(item.path);

	for (const std::string& accepted : consumer.extensions)
	{
		if (accepted == kAnyFile || accepted == extension)
			return true;
	}

	return false;
}

std::vector<DropRouting::Delivery> DropRouting::Route(const std::vector<Consumer>& active,
	const std::vector<Item>& items, std::vector<std::string>& outUnclaimed)
{
	std::vector<Delivery> deliveries;

	for (const Item& item : items)
	{
		const Consumer* const owner = Owner(active, item);

		if (owner == nullptr)
		{
			outUnclaimed.push_back(item.path);
			continue;
		}

		DeliveryFor(deliveries, owner->id).paths.push_back(item.path);
	}

	return deliveries;
}
