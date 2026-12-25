#pragma once

#include "Core/FileIndex.h"

#include <cstdint>
#include <map>
#include <string>

namespace PatchDigest
{
	using Files = std::map<std::string, std::string>;

	void Collect(const FileIndex& index, Files& files);
	uint32_t Of(const Files& files);
}
