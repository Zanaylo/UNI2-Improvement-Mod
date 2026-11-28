#include "Game/Audio/MusicAlbums.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace {

struct KnownSource
{
	const char* tag;
	const char* label;
};

constexpr KnownSource kKnown[] = {
	{ "UNI2", "UNDER NIGHT IN-BIRTH II Sys:Celes" },
	{ "UNI", "UNDER NIGHT IN-BIRTH Exe:Late" },
	{ "MBTL", "MELTY BLOOD: TYPE LUMINA" },
	{ "MBAA", "MELTY BLOOD Actress Again Current Code" },
	{ "DFCI", "DENGEKI BUNKO FIGHTING CLIMAX IGNITION" },
};

constexpr int kUnknownRank = static_cast<int>(sizeof(kKnown) / sizeof(kKnown[0]));
constexpr size_t kMostInitials = 3;
constexpr size_t kShortTag = 4;

int RankOf(const std::string& tag)
{
	for (int rank = 0; rank < kUnknownRank; ++rank)
	{
		if (tag == kKnown[rank].tag)
			return rank;
	}

	return kUnknownRank;
}

bool LessIgnoringCase(const std::string& left, const std::string& right)
{
	return std::lexicographical_compare(left.begin(), left.end(), right.begin(), right.end(),
		[](char a, char b) { return tolower(static_cast<unsigned char>(a)) < tolower(static_cast<unsigned char>(b)); });
}

}

std::string MusicAlbums::Label(const std::string& tag)
{
	const int rank = RankOf(tag);
	return rank < kUnknownRank ? std::string(kKnown[rank].label) : tag;
}

std::string MusicAlbums::Initials(const std::string& tag)
{
	if (tag.size() <= kShortTag && tag.find(' ') == std::string::npos)
		return tag;

	std::string initials;
	bool wordStart = true;

	for (char c : tag)
	{
		if (isspace(static_cast<unsigned char>(c)))
		{
			wordStart = true;
			continue;
		}

		if (wordStart && initials.size() < kMostInitials)
			initials.push_back(static_cast<char>(toupper(static_cast<unsigned char>(c))));

		wordStart = false;
	}

	return initials;
}

std::vector<MusicAlbums::Album> MusicAlbums::Ordered(std::vector<Album> albums)
{
	std::stable_sort(albums.begin(), albums.end(), [](const Album& left, const Album& right) {
		const int leftRank = RankOf(left.tag);
		const int rightRank = RankOf(right.tag);

		if (leftRank != rightRank)
			return leftRank < rightRank;

		return LessIgnoringCase(left.tag, right.tag);
	});

	return albums;
}
