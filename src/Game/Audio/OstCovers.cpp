#include "Game/Audio/OstCovers.h"

namespace {

constexpr ImageOps::Rect kWholeImage = { 0, 0, 0, 0 };

constexpr OstCovers::Source kSources[] = {
	{ "UNI2", "https://i.ytimg.com/vi/FpjYuU5MWLU/maxresdefault.jpg", kWholeImage },
	{ "UNI", "https://is1-ssl.mzstatic.com/image/thumb/Music112/v4/ef/97/ba/"
		"ef97bafd-4141-1693-e09a-28594c52b69a/859751514034.png/600x600bb.jpg", kWholeImage },
	{ "MBTL", "https://i.ytimg.com/vi/7cUVbqDeLVg/maxresdefault.jpg", kWholeImage },
	{ "MBAA", "https://i.ytimg.com/vi/PeDJEO5ghZs/maxresdefault.jpg", kWholeImage },
	{ "DFCI", "https://i.ytimg.com/vi/IFve5qdibFc/maxresdefault.jpg", { 280, 0, 720, 720 } },
};

bool IsWhole(const ImageOps::Rect& area)
{
	return area.width <= 0 || area.height <= 0;
}

}

const OstCovers::Source* OstCovers::Find(const std::string& tag)
{
	for (const Source& source : kSources)
	{
		if (tag == source.tag)
			return &source;
	}

	return nullptr;
}

ImageOps::Rect OstCovers::RegionFor(const Source& source, int imageWidth, int imageHeight)
{
	const ImageOps::Rect whole = { 0, 0, imageWidth, imageHeight };

	if (IsWhole(source.region) || imageWidth != kFrameWidth || imageHeight != kFrameHeight)
		return whole;

	return source.region;
}
