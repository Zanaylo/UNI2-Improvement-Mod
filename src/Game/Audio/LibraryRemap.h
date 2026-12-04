#pragma once

#include <string>
#include <vector>

namespace LibraryRemap
{
	int Id(int id, const std::vector<std::string>& before, const std::vector<std::string>& after, int firstId);

	std::string FileOf(int id, const std::vector<std::string>& files, int firstId);
	int IdOf(const char* file, const std::vector<std::string>& files, int firstId);
	bool IsMissingFile(const char* ref, int resolved);
}
