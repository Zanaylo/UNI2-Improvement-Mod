#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace FileDialogPaths
{
	std::vector<std::string> SplitMultiSelect(const char* buffer, size_t size);
}
