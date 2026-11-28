#pragma once

#include "Training/Setups/SetupList.h"

#include <vector>

namespace SetupStore
{
	std::vector<SetupList::Entry> Load();
	bool Save(const std::vector<SetupList::Entry>& entries);
}
