#include "Core/FileDialogPaths.h"

namespace {

std::vector<std::string> SplitParts(const char* buffer, size_t size)
{
	std::vector<std::string> parts;
	size_t start = 0;

	for (size_t i = 0; i <= size; ++i)
	{
		if (i < size && buffer[i] != '\0')
			continue;

		if (i == start)
			break;

		parts.emplace_back(buffer + start, i - start);
		start = i + 1;
	}

	return parts;
}

std::string Join(const std::string& folder, const std::string& name)
{
	if (!folder.empty() && (folder.back() == '\\' || folder.back() == '/'))
		return folder + name;

	return folder + "\\" + name;
}

}

std::vector<std::string> FileDialogPaths::SplitMultiSelect(const char* buffer, size_t size)
{
	if (buffer == nullptr)
		return {};

	std::vector<std::string> parts = SplitParts(buffer, size);

	if (parts.size() < 2)
		return parts;

	std::vector<std::string> paths;
	paths.reserve(parts.size() - 1);

	for (size_t i = 1; i < parts.size(); ++i)
		paths.push_back(Join(parts[0], parts[i]));

	return paths;
}
