#include "Game/Audio/OstCoverFetch.h"

#include "Core/FileSystem.h"
#include "Core/Formats/ImageDecode.h"
#include "Core/Formats/ImageOps.h"
#include "Core/Formats/PngImage.h"
#include "Core/logger.h"
#include "Game/Audio/MusicCovers.h"
#include "Game/Audio/OstCovers.h"
#include "Web/Http.h"

#include <Windows.h>

#include <algorithm>

namespace {


std::string TemporaryFile(const std::string& tag, const char* extension)
{
	char folder[MAX_PATH] = {};
	GetTempPathA(MAX_PATH, folder);
	return std::string(folder) + "uni2im_cover_" + tag + extension;
}

ImageOps::Image Limited(const ImageOps::Image& image)
{
	const int longest = (std::max)(image.width, image.height);

	if (longest <= OstCovers::kCoverLongest)
		return image;

	return ImageOps::Resized(image, image.width * OstCovers::kCoverLongest / longest,
		image.height * OstCovers::kCoverLongest / longest);
}

bool MakeCover(const OstCovers::Source& source, const std::string& downloaded, const std::string& png)
{
	std::vector<uint8_t> blob;
	ImageDecode::Image image;

	if (!ReadWholeFile(downloaded, blob) || !ImageDecode::Decode(blob, image))
		return false;

	const ImageOps::Image cropped = ImageOps::Crop(image, OstCovers::RegionFor(source, image.width, image.height));
	const ImageOps::Image cover = Limited(cropped);

	std::vector<uint8_t> encoded;
	return PngImage::Encode(cover.width, cover.height, cover.pixels, encoded) && WriteWholeFile(png, encoded);
}

bool FetchOne(Web::Job& job, const std::string& tag)
{
	const OstCovers::Source* const source = OstCovers::Find(tag);

	if (source == nullptr)
		return false;

	const std::string downloaded = TemporaryFile(tag, ".img");
	const std::string png = TemporaryFile(tag, ".png");
	std::string error;

	job.SetSource(source->url);
	bool made = Http::Download(source->url, downloaded, &job, error) && MakeCover(*source, downloaded, png);
	made = made && MusicCovers::Set(CoverPaths::Kind::Tag, tag, png, error);

	DeleteFileA(downloaded.c_str());
	DeleteFileA(png.c_str());

	if (!made)
		LOG("OST covers: no cover for %s (%s)", tag.c_str(), error.empty() ? "the image could not be used" : error.c_str());

	return made;
}

}

void OstCoverFetch::Start(const std::vector<std::string>& tagsWithoutCover)
{
	if (m_job.IsRunning())
		return;

	std::vector<std::string> wanted;

	for (const std::string& tag : tagsWithoutCover)
	{
		if (OstCovers::Find(tag) == nullptr || !m_tried.insert(tag).second)
			continue;

		wanted.push_back(tag);
	}

	if (wanted.empty())
		return;

	m_job.Start("covers", [tags = wanted](Web::Job& job) {
		int made = 0;

		for (const std::string& tag : tags)
		{
			if (job.CancelRequested())
				break;

			made += FetchOne(job, tag) ? 1 : 0;
		}

		return made > 0;
	});
}

bool OstCoverFetch::TakeFinished()
{
	bool succeeded = false;

	if (!m_job.TakeCompletion(succeeded))
		return false;

	return succeeded;
}

void OstCoverFetch::Retry(const std::string& tag)
{
	m_tried.erase(tag);
}
