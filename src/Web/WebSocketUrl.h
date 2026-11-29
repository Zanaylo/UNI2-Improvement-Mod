#pragma once

#include <cstdint>
#include <string>

namespace WebSocketUrl
{
	struct Target
	{
		bool secure = false;
		uint16_t port = 0;
		std::string host;
		std::string path;
	};

	bool Parse(const std::string& url, Target& out);
}
