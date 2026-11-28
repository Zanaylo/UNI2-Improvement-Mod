#pragma once

#include <string>
#include <vector>

namespace DropRouting
{
	struct Consumer
	{
		std::string id;
		std::vector<std::string> extensions;
		bool takesFolders;
		int priority;
	};

	struct Item
	{
		std::string path;
		bool folder;
	};

	struct Delivery
	{
		std::string consumer;
		std::vector<std::string> paths;
	};

	std::string ExtensionOf(const std::string& path);
	bool Accepts(const Consumer& consumer, const Item& item);

	std::vector<Delivery> Route(const std::vector<Consumer>& active, const std::vector<Item>& items,
		std::vector<std::string>& outUnclaimed);
}
