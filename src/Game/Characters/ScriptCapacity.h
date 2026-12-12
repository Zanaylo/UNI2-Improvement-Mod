#pragma once

#include <string>

namespace ScriptCapacity
{
	constexpr int kNone = -1;

	int Capacity(const std::string& script);

	std::string Raise(const std::string& script, int capacity);
}
