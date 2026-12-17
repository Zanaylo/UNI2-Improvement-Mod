#pragma once

#include <string>
#include <vector>

class FileIndex;

namespace AddedCharacters
{
	struct File
	{
		std::string name;
		std::string path;
	};

	struct Character
	{
		int number;
		std::vector<File> files;
	};

	void Learn(const FileIndex& served, const std::vector<int>& shipped, const std::vector<int>& defined);
	void Clear();

	std::vector<int> Shipped();
	std::vector<Character> List(long& outRevision);
	long Revision();
}
