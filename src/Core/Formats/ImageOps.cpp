#include "Core/Formats/ImageOps.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

constexpr size_t kChannels = 4;
constexpr int kAlpha = 3;
constexpr float kOpaque = 255.0f;

struct Tap
{
	int index;
	float weight;
};

using Taps = std::vector<std::vector<Tap>>;

Taps Shrinking(int from, int to)
{
	Taps taps(to);
	const float scale = static_cast<float>(from) / to;

	for (int target = 0; target < to; ++target)
	{
		const float begin = target * scale;
		const float end = begin + scale;

		for (int source = static_cast<int>(begin); source < from && source < end; ++source)
		{
			const float covered = std::min(end, source + 1.0f) - std::max(begin, static_cast<float>(source));

			if (covered > 0.0f)
				taps[target].push_back(Tap{ source, covered / scale });
		}
	}

	return taps;
}

Taps Growing(int from, int to)
{
	Taps taps(to);
	const float scale = static_cast<float>(from) / to;

	for (int target = 0; target < to; ++target)
	{
		const float centre = (target + 0.5f) * scale - 0.5f;
		const int left = static_cast<int>(std::floor(centre));
		const float right = centre - left;

		taps[target].push_back(Tap{ std::clamp(left, 0, from - 1), 1.0f - right });
		taps[target].push_back(Tap{ std::clamp(left + 1, 0, from - 1), right });
	}

	return taps;
}

Taps TapsFor(int from, int to)
{
	return to < from ? Shrinking(from, to) : Growing(from, to);
}

std::vector<Tap> Covered(int from, double begin, double end)
{
	std::vector<Tap> out;
	const double span = end - begin;
	const int last = std::min(from, static_cast<int>(std::ceil(end)));

	for (int source = std::max(0, static_cast<int>(std::floor(begin))); source < last; ++source)
	{
		const double covered = std::min(end, source + 1.0) - std::max(begin, static_cast<double>(source));

		if (covered > 0.0)
			out.push_back(Tap{ source, static_cast<float>(covered / span) });
	}

	return out;
}

std::vector<Tap> Sampled(int from, double centre)
{
	if (centre < 0.0 || centre >= from)
		return std::vector<Tap>();

	const double sample = centre - 0.5;
	const int left = static_cast<int>(std::floor(sample));
	const float right = static_cast<float>(sample - left);

	return std::vector<Tap>{ Tap{ std::clamp(left, 0, from - 1), 1.0f - right },
		Tap{ std::clamp(left + 1, 0, from - 1), right } };
}

Taps Placed(int from, int to, double scale, double offset)
{
	Taps taps(static_cast<size_t>(to));

	for (int target = 0; target < to; ++target)
	{
		const double one = (target - offset) / scale;
		const double other = (target + 1.0 - offset) / scale;
		const double begin = std::min(one, other);
		const double end = std::max(one, other);

		taps[static_cast<size_t>(target)] = end - begin > 1.0 ? Covered(from, begin, end) : Sampled(from, (begin + end) * 0.5);
	}

	return taps;
}

std::vector<float> Premultiplied(const ImageOps::Image& source)
{
	std::vector<float> out(source.pixels.size());

	for (size_t at = 0; at < source.pixels.size(); at += kChannels)
	{
		const float alpha = source.pixels[at + kAlpha] / kOpaque;

		for (int c = 0; c < kAlpha; ++c)
			out[at + c] = source.pixels[at + c] * alpha;

		out[at + kAlpha] = source.pixels[at + kAlpha];
	}

	return out;
}

uint8_t Byte(float value)
{
	return static_cast<uint8_t>(std::clamp(value + 0.5f, 0.0f, kOpaque));
}

void Store(const float* premultiplied, uint8_t* out)
{
	const float alpha = premultiplied[kAlpha];
	out[kAlpha] = Byte(alpha);

	if (alpha <= 0.0f)
	{
		out[0] = out[1] = out[2] = 0;
		return;
	}

	for (int c = 0; c < kAlpha; ++c)
		out[c] = Byte(premultiplied[c] * kOpaque / alpha);
}

bool Inside(const ImageOps::Image& image, int x, int y)
{
	return x >= 0 && y >= 0 && x < image.width && y < image.height;
}

uint8_t* PixelAt(ImageOps::Image& image, int x, int y)
{
	return &image.pixels[(static_cast<size_t>(y) * image.width + x) * kChannels];
}

const uint8_t* PixelAt(const ImageOps::Image& image, int x, int y)
{
	return &image.pixels[(static_cast<size_t>(y) * image.width + x) * kChannels];
}

constexpr uint8_t kOpen = 0;
constexpr uint8_t kQueued = 1;
constexpr uint8_t kFilled = 2;
constexpr int kBleedPasses = 16;
constexpr int kSteps[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };

void QueueNeighbours(const ImageOps::Image& image, std::vector<uint8_t>& state, int at, std::vector<int>& out)
{
	const int x = at % image.width;
	const int y = at / image.width;

	for (const int* step : kSteps)
	{
		const int nx = x + step[0];
		const int ny = y + step[1];

		if (!Inside(image, nx, ny))
			continue;

		const int next = ny * image.width + nx;

		if (state[static_cast<size_t>(next)] != kOpen)
			continue;

		state[static_cast<size_t>(next)] = kQueued;
		out.push_back(next);
	}
}

void Blend(ImageOps::Image& image, const std::vector<uint8_t>& state, int at)
{
	const int x = at % image.width;
	const int y = at / image.width;
	int total[kAlpha] = {};
	int near = 0;

	for (const int* step : kSteps)
	{
		const int nx = x + step[0];
		const int ny = y + step[1];

		if (!Inside(image, nx, ny) || state[static_cast<size_t>(ny * image.width + nx)] != kFilled)
			continue;

		const uint8_t* const source = PixelAt(image, nx, ny);

		for (int c = 0; c < kAlpha; ++c)
			total[c] += source[c];

		++near;
	}

	if (near == 0)
		return;

	uint8_t* const pixel = PixelAt(image, x, y);

	for (int c = 0; c < kAlpha; ++c)
		pixel[c] = static_cast<uint8_t>(total[c] / near);
}

}

namespace {

constexpr int kMaxSide = 8192;
constexpr uint64_t kMaxPixels = 16777216ull;

bool ValidSize(int width, int height)
{
	if (width <= 0 || height <= 0 || width > kMaxSide || height > kMaxSide)
		return false;

	return static_cast<uint64_t>(width) * static_cast<uint64_t>(height) <= kMaxPixels;
}

bool HasValidPixels(const ImageOps::Image& image)
{
	if (!ValidSize(image.width, image.height))
		return false;

	return image.pixels.size() >= static_cast<uint64_t>(image.width) * static_cast<uint64_t>(image.height) * kChannels;
}

}

ImageOps::Image ImageOps::Blank(int width, int height, uint32_t bgra)
{
	Image out;

	if (!ValidSize(width, height))
		return out;

	out.width = width;
	out.height = height;
	out.pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * kChannels);

	for (size_t at = 0; at < out.pixels.size(); at += kChannels)
	{
		for (size_t c = 0; c < kChannels; ++c)
			out.pixels[at + c] = static_cast<uint8_t>(bgra >> (8 * c));
	}

	return out;
}

ImageOps::Image ImageOps::Crop(const Image& source, const Rect& area)
{
	Image out = Blank(area.width, area.height);

	if (!HasValidPixels(out) || !HasValidPixels(source))
		return out;

	for (int y = 0; y < area.height; ++y)
	{
		for (int x = 0; x < area.width; ++x)
		{
			if (!Inside(source, area.x + x, area.y + y))
				continue;

			memcpy(PixelAt(out, x, y), PixelAt(source, area.x + x, area.y + y), kChannels);
		}
	}

	return out;
}

ImageOps::Image ImageOps::Resized(const Image& source, int width, int height)
{
	if (!ValidSize(width, height) || !HasValidPixels(source))
		return Blank(width, height);

	const Taps across = TapsFor(source.width, width);
	const Taps down = TapsFor(source.height, height);
	const std::vector<float> premultiplied = Premultiplied(source);

	std::vector<float> rows(static_cast<size_t>(width) * source.height * kChannels, 0.0f);

	for (int y = 0; y < source.height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			float* const sum = &rows[(static_cast<size_t>(y) * width + x) * kChannels];

			for (const Tap& tap : across[x])
			{
				const float* const in =
					&premultiplied[(static_cast<size_t>(y) * source.width + tap.index) * kChannels];

				for (size_t c = 0; c < kChannels; ++c)
					sum[c] += in[c] * tap.weight;
			}
		}
	}

	Image out = Blank(width, height);

	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			float sum[kChannels] = {};

			for (const Tap& tap : down[y])
			{
				const float* const in = &rows[(static_cast<size_t>(tap.index) * width + x) * kChannels];

				for (size_t c = 0; c < kChannels; ++c)
					sum[c] += in[c] * tap.weight;
			}

			Store(sum, PixelAt(out, x, y));
		}
	}

	return out;
}

ImageOps::Image ImageOps::Covering(const Image& source, int width, int height, float focusX,
	float focusY)
{
	if (!ValidSize(width, height) || !HasValidPixels(source))
		return Blank(width, height);

	const float scale = std::max(static_cast<float>(width) / source.width,
		static_cast<float>(height) / source.height);
	const int cropWidth = std::clamp(static_cast<int>(std::round(width / scale)), 1, source.width);
	const int cropHeight = std::clamp(static_cast<int>(std::round(height / scale)), 1, source.height);
	const int left = std::clamp(static_cast<int>(std::round(focusX * source.width)) - cropWidth / 2, 0,
		source.width - cropWidth);
	const int top = std::clamp(static_cast<int>(std::round(focusY * source.height)) - cropHeight / 2, 0,
		source.height - cropHeight);

	return Resized(Crop(source, Rect{ left, top, cropWidth, cropHeight }), width, height);
}

ImageOps::Image ImageOps::Contained(const Image& source, int width, int height, float anchorX,
	float anchorY)
{
	Image out = Blank(width, height);

	if (source.width <= 0 || source.height <= 0)
		return out;

	const float scale = std::min(static_cast<float>(width) / source.width,
		static_cast<float>(height) / source.height);
	const int scaledWidth = std::max(1, static_cast<int>(source.width * scale));
	const int scaledHeight = std::max(1, static_cast<int>(source.height * scale));

	const Image scaled = Resized(source, scaledWidth, scaledHeight);

	Copy(out, scaled, static_cast<int>((width - scaledWidth) * anchorX),
		static_cast<int>((height - scaledHeight) * anchorY));

	return out;
}

ImageOps::Image ImageOps::Mapped(const Image& source, int width, int height, const Affine& place)
{
	Image out = Blank(std::max(width, 0), std::max(height, 0));

	if (out.pixels.empty() || source.width <= 0 || source.height <= 0 || place.scaleX == 0.0 || place.scaleY == 0.0)
		return out;

	const Taps across = Placed(source.width, width, place.scaleX, place.x);
	const Taps down = Placed(source.height, height, place.scaleY, place.y);

	for (int y = 0; y < height; ++y)
	{
		const std::vector<Tap>& rows = down[static_cast<size_t>(y)];

		if (rows.empty())
			continue;

		for (int x = 0; x < width; ++x)
		{
			const std::vector<Tap>& columns = across[static_cast<size_t>(x)];

			if (columns.empty())
				continue;

			float sum[kChannels] = {};

			for (const Tap& row : rows)
			{
				for (const Tap& column : columns)
				{
					const uint8_t* const in = PixelAt(source, column.index, row.index);
					const float alpha = in[kAlpha] * row.weight * column.weight;

					for (int c = 0; c < kAlpha; ++c)
						sum[c] += in[c] * alpha / kOpaque;

					sum[kAlpha] += alpha;
				}
			}

			Store(sum, PixelAt(out, x, y));
		}
	}

	return out;
}

void ImageOps::Copy(Image& target, const Image& source, int x, int y)
{
	for (int row = 0; row < source.height; ++row)
	{
		for (int column = 0; column < source.width; ++column)
		{
			if (!Inside(target, x + column, y + row))
				continue;

			memcpy(PixelAt(target, x + column, y + row), PixelAt(source, column, row), kChannels);
		}
	}
}

void ImageOps::Over(Image& target, const Image& source, int x, int y)
{
	for (int row = 0; row < source.height; ++row)
	{
		for (int column = 0; column < source.width; ++column)
		{
			if (!Inside(target, x + column, y + row))
				continue;

			const uint8_t* const top = PixelAt(source, column, row);
			uint8_t* const under = PixelAt(target, x + column, y + row);

			const float topAlpha = top[kAlpha] / kOpaque;
			const float underAlpha = under[kAlpha] / kOpaque;
			const float alpha = topAlpha + underAlpha * (1.0f - topAlpha);

			if (alpha <= 0.0f)
				continue;

			for (int c = 0; c < kAlpha; ++c)
			{
				under[c] = Byte((top[c] * topAlpha + under[c] * underAlpha * (1.0f - topAlpha)) /
					alpha);
			}

			under[kAlpha] = Byte(alpha * kOpaque);
		}
	}
}

void ImageOps::Add(Image& target, const Image& source, int x, int y, float strength)
{
	for (int row = 0; row < source.height; ++row)
	{
		for (int column = 0; column < source.width; ++column)
		{
			if (!Inside(target, x + column, y + row))
				continue;

			const uint8_t* const top = PixelAt(source, column, row);
			uint8_t* const under = PixelAt(target, x + column, y + row);
			const float weight = top[kAlpha] / kOpaque * strength;

			for (int c = 0; c < kAlpha; ++c)
				under[c] = Byte((std::min)(kOpaque, under[c] + top[c] * weight));
		}
	}
}

void ImageOps::Faded(Image& image, float opacity)
{
	for (size_t at = kAlpha; at < image.pixels.size(); at += kChannels)
		image.pixels[at] = Byte(image.pixels[at] * opacity);
}

void ImageOps::Bleed(Image& image)
{
	if (!HasValidPixels(image))
		return;

	const int width = image.width;
	const int height = image.height;
	std::vector<uint8_t> state(static_cast<size_t>(width) * height, kOpen);
	long long sum[kAlpha] = {};
	long long count = 0;

	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const uint8_t* const pixel = PixelAt(image, x, y);

			if (pixel[kAlpha] == 0)
				continue;

			state[static_cast<size_t>(y) * width + x] = kFilled;

			for (int c = 0; c < kAlpha; ++c)
				sum[c] += pixel[c];

			++count;
		}
	}

	if (count == 0)
		return;

	std::vector<int> frontier;

	for (int at = 0; at < width * height; ++at)
	{
		if (state[static_cast<size_t>(at)] == kFilled)
			QueueNeighbours(image, state, at, frontier);
	}

	for (int pass = 0; pass < kBleedPasses && !frontier.empty(); ++pass)
	{
		for (int at : frontier)
			Blend(image, state, at);

		for (int at : frontier)
			state[static_cast<size_t>(at)] = kFilled;

		std::vector<int> next;

		for (int at : frontier)
			QueueNeighbours(image, state, at, next);

		frontier.swap(next);
	}

	for (int at = 0; at < width * height; ++at)
	{
		if (state[static_cast<size_t>(at)] == kFilled)
			continue;

		uint8_t* const pixel = PixelAt(image, at % width, at / width);

		for (int c = 0; c < kAlpha; ++c)
			pixel[c] = static_cast<uint8_t>(sum[c] / count);
	}
}

void ImageOps::Fill(Image& target, const Rect& area, uint32_t bgra)
{
	for (int y = area.y; y < area.y + area.height; ++y)
	{
		for (int x = area.x; x < area.x + area.width; ++x)
		{
			if (!Inside(target, x, y))
				continue;

			uint8_t* const pixel = PixelAt(target, x, y);

			for (size_t c = 0; c < kChannels; ++c)
				pixel[c] = static_cast<uint8_t>(bgra >> (8 * c));
		}
	}
}

void ImageOps::Grey(Image& image, float brightness)
{
	for (size_t at = 0; at < image.pixels.size(); at += kChannels)
	{
		uint8_t* const pixel = &image.pixels[at];
		const float luma = 0.114f * pixel[0] + 0.587f * pixel[1] + 0.299f * pixel[2];
		const uint8_t value = Byte(luma * brightness);

		pixel[0] = pixel[1] = pixel[2] = value;
	}
}

void ImageOps::Multiply(Image& image, uint32_t bgra)
{
	for (size_t at = 0; at < image.pixels.size(); at += kChannels)
	{
		for (int c = 0; c < kAlpha; ++c)
		{
			const uint32_t factor = (bgra >> (8 * c)) & 0xff;
			image.pixels[at + c] = static_cast<uint8_t>(image.pixels[at + c] * factor / 255);
		}
	}
}

ImageOps::Figure ImageOps::FigureOf(const Image& image, uint8_t threshold)
{
	int left = image.width;
	int top = image.height;
	int right = -1;
	int bottom = -1;
	double mass = 0.0;
	double sumX = 0.0;
	double sumY = 0.0;

	for (int y = 0; y < image.height; ++y)
	{
		for (int x = 0; x < image.width; ++x)
		{
			if (PixelAt(image, x, y)[kAlpha] <= threshold)
				continue;

			left = std::min(left, x);
			top = std::min(top, y);
			right = std::max(right, x);
			bottom = std::max(bottom, y);
			mass += 1.0;
			sumX += x;
			sumY += y;
		}
	}

	if (mass <= 0.0)
		return Figure{ 0.0, 0.0, 0.0, Rect{ 0, 0, 0, 0 } };

	return Figure{ mass, sumX / mass, sumY / mass, Rect{ left, top, right - left + 1, bottom - top + 1 } };
}

ImageOps::Rect ImageOps::OpaqueBounds(const Image& image, uint8_t threshold)
{
	return FigureOf(image, threshold).bounds;
}

float ImageOps::OpaqueCentreX(const Image& image, int firstRow, int rowCount, uint8_t threshold)
{
	double sum = 0.0;
	double count = 0.0;

	const int last = std::min(image.height, firstRow + rowCount);

	for (int y = std::max(0, firstRow); y < last; ++y)
	{
		for (int x = 0; x < image.width; ++x)
		{
			if (PixelAt(image, x, y)[kAlpha] <= threshold)
				continue;

			sum += x;
			count += 1.0;
		}
	}

	return count > 0.0 ? static_cast<float>(sum / count) : image.width * 0.5f;
}

ImageOps::Image ImageOps::Blurred(const Image& source, int radius)
{
	if (radius <= 0 || !HasValidPixels(source))
		return source;

	radius = std::min(radius, std::max(source.width, source.height));

	const std::vector<float> premultiplied = Premultiplied(source);
	const float window = static_cast<float>(radius * 2 + 1);
	std::vector<float> rows(premultiplied.size(), 0.0f);

	for (int y = 0; y < source.height; ++y)
	{
		for (int x = 0; x < source.width; ++x)
		{
			float* const sum = &rows[(static_cast<size_t>(y) * source.width + x) * kChannels];

			for (int at = std::max(0, x - radius); at <= std::min(source.width - 1, x + radius); ++at)
			{
				for (size_t c = 0; c < kChannels; ++c)
					sum[c] += premultiplied[(static_cast<size_t>(y) * source.width + at) * kChannels + c] / window;
			}
		}
	}

	Image out = Blank(source.width, source.height);

	for (int y = 0; y < source.height; ++y)
	{
		for (int x = 0; x < source.width; ++x)
		{
			float sum[kChannels] = {};

			for (int at = std::max(0, y - radius); at <= std::min(source.height - 1, y + radius); ++at)
			{
				for (size_t c = 0; c < kChannels; ++c)
					sum[c] += rows[(static_cast<size_t>(at) * source.width + x) * kChannels + c] / window;
			}

			Store(sum, PixelAt(out, x, y));
		}
	}

	return out;
}
