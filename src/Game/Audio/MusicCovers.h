#pragma once

#include "Game/Audio/CoverPaths.h"

#include <string>

namespace MusicCovers
{
	std::string Find(CoverPaths::Kind kind, const std::string& name);
	bool Set(CoverPaths::Kind kind, const std::string& name, const std::string& image, std::string& outError);
	bool Clear(CoverPaths::Kind kind, const std::string& name);
}
