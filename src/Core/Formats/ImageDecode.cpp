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

	if (width <= 0 || height <= 0 || width > kLargestSide || height > kLargestSide)
		return false;

	stbi_uc* const rgba = stbi_load_from_memory(blob.data(), static_cast<int>(blob.size()), &width,
		&height, &channels, kChannels);

	if (rgba == nullptr)
		return false;

	out.width = width;
	out.height = height;
	out.pixels.assign(rgba, rgba + static_cast<size_t>(width) * height * kChannels);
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

	const int width = std::max(1, out.width * maxSide / longest);
	const int height = std::max(1, out.height * maxSide / longest);

	out = ImageOps::Resized(out, width, height);
	return true;
}
