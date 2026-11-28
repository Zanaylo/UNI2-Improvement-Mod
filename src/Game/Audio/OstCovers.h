#pragma once

#include "Core/Formats/ImageOps.h"

#include <string>

namespace OstCovers
{
	constexpr int kCoverLongest = 640;
	constexpr int kFrameWidth = 1280;
	constexpr int kFrameHeight = 720;

	struct Source
	{
		const char* tag;
		const char* url;
		ImageOps::Rect region;
	};

	const Source* Find(const std::string& tag);
	ImageOps::Rect RegionFor(const Source& source, int imageWidth, int imageHeight);
}
