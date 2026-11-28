#pragma once

#include "Overlay/Framework/DropRouting.h"

#include <functional>
#include <string>
#include <vector>

namespace DropRouter
{
	using Handler = std::function<void(const std::vector<std::string>& paths)>;

	void Register(const DropRouting::Consumer& consumer, Handler handler);
	void Unregister(const std::string& id);
	void SetActive(const std::string& id, bool active);

	void Dispatch();
}
