#include "Core/Formats/ImageDecode.h"

#include "Core/Formats/ImageOps.h"

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma warning(push, 0)
#include "stb_image.h"
#pragma warning(pop)

#include <algorithm>
#include <climits>

namespace {

constexpr int kChannels = 4;
constexpr int kLargestSide = 8192;
constexpr uint64_t kMaxPixels = 16777216ull;

bool ValidDimensions(int width, int height)
{
	if (width <= 0 || height <= 0 || width > kLargestSide || height > kLargestSide)
		return false;

	return static_cast<uint64_t>(width) * static_cast<uint64_t>(height) <= kMaxPixels;
}

void SwapRedAndBlue(std::vector<uint8_t>& pixels)
{
	for (size_t i = 0; i + 2 < pixels.size(); i += kChannels)
		std::swap(pixels[i], pixels[i + 2]);
}

}

bool ImageDecode::Decode(const std::vector<uint8_t>& blob, Image& out)
{
	out = Image();

	if (blob.empty() || blob.size() > static_cast<size_t>(INT_MAX))
		return false;

	int width = 0;
	int height = 0;
	int channels = 0;

	if (!stbi_info_from_memory(blob.data(), static_cast<int>(blob.size()), &width, &height, &channels))
		return false;

	if (!ValidDimensions(width, height))
		return false;

	stbi_uc* const rgba = stbi_load_from_memory(blob.data(), static_cast<int>(blob.size()), &width,
		&height, &channels, kChannels);

	if (rgba == nullptr)
		return false;

	if (!ValidDimensions(width, height))
	{
		stbi_image_free(rgba);
		return false;
	}

	out.width = width;
	out.height = height;
	out.pixels.assign(rgba, rgba + static_cast<size_t>(width) * static_cast<size_t>(height) * kChannels);
	stbi_image_free(rgba);

	SwapRedAndBlue(out.pixels);
	return true;
}

bool ImageDecode::DecodeFitted(const std::vector<uint8_t>& blob, int maxSide, Image& out)
{
	if (!ImageDecode::Decode(blob, out))
		return false;

	const int longest = std::max(out.width, out.height);

	if (maxSide <= 0 || longest <= maxSide)
		return true;

	const int width = static_cast<int>(std::max<int64_t>(1,
		static_cast<int64_t>(out.width) * static_cast<int64_t>(maxSide) / longest));
	const int height = static_cast<int>(std::max<int64_t>(1,
		static_cast<int64_t>(out.height) * static_cast<int64_t>(maxSide) / longest));

	out = ImageOps::Resized(out, width, height);
	return true;
}
