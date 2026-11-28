#pragma once

#include <string>
#include <vector>

namespace MusicAlbums
{
	struct Album
	{
		std::string tag;
		int tracks = 0;
	};

	std::string Label(const std::string& tag);
	std::string Initials(const std::string& tag);
	std::vector<Album> Ordered(std::vector<Album> albums);
}
