#pragma once

#include <string>

namespace TextFile
{
	std::string ReadAll(const std::string& path);
	bool WriteReplacing(const std::string& path, const std::string& text);
}
