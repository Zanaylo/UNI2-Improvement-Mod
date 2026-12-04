#include "Game/Audio/LibraryRemap.h"

#include <cstring>

namespace {

bool IsNumber(const char* text)
{
	const char* cursor = text[0] == '-' ? text + 1 : text;

	if (*cursor == '\0')
		return false;

	for (; *cursor != '\0'; ++cursor)
	{
		if (*cursor < '0' || *cursor > '9')
			return false;
	}

	return true;
}

}

int LibraryRemap::Id(int id, const std::vector<std::string>& before, const std::vector<std::string>& after,
	int firstId)
{
	const std::string file = FileOf(id, before, firstId);

	if (file.empty())
		return id;

	return IdOf(file.c_str(), after, firstId);
}

std::string LibraryRemap::FileOf(int id, const std::vector<std::string>& files, int firstId)
{
	const int index = id - firstId;

	if (index < 0 || index >= static_cast<int>(files.size()))
		return {};

	return files[index];
}

int LibraryRemap::IdOf(const char* file, const std::vector<std::string>& files, int firstId)
{
	if (file == nullptr || file[0] == '\0')
		return -1;

	for (size_t at = 0; at < files.size(); ++at)
	{
		if (_stricmp(files[at].c_str(), file) == 0)
			return firstId + static_cast<int>(at);
	}

	return -1;
}

bool LibraryRemap::IsMissingFile(const char* ref, int resolved)
{
	if (resolved >= 0 || ref == nullptr || ref[0] == '\0')
		return false;

	return !IsNumber(ref);
}
