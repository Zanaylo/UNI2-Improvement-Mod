#include "Core/Formats/PngImage.h"

#include "Core/Formats/Deflate.h"

#include <cstring>

namespace {

constexpr size_t kSignature = 8;
constexpr size_t kChunkFrame = 12;
constexpr size_t kHeaderBody = 13;
constexpr size_t kZlibHeader = 2;
constexpr size_t kZlibTrailer = 4;
constexpr int kMaxSide = 8192;
constexpr uint64_t kMaxPixels = 16777216ull;
constexpr size_t kMaxStreamBytes = 64 * 1024 * 1024;

bool ValidDimensions(int width, int height)
{
	if (width <= 0 || height <= 0 || width > kMaxSide || height > kMaxSide)
		return false;

	return static_cast<uint64_t>(width) * static_cast<uint64_t>(height) <= kMaxPixels;
}

const uint8_t kMagic[kSignature] = { 137, 'P', 'N', 'G', 13, 10, 26, 10 };

uint32_t Big32(const std::vector<uint8_t>& blob, size_t at)
{
	return (static_cast<uint32_t>(blob[at]) << 24) | (static_cast<uint32_t>(blob[at + 1]) << 16) |
		(static_cast<uint32_t>(blob[at + 2]) << 8) | static_cast<uint32_t>(blob[at + 3]);
}

int ChannelsOf(int colour)
{
	if (colour == 0 || colour == 3)
		return 1;

	if (colour == 2)
		return 3;

	if (colour == 4)
		return 2;

	if (colour == 6)
		return 4;

	return 0;
}

int Paeth(int left, int above, int corner)
{
	const int guess = left + above - corner;
	const int toLeft = guess > left ? guess - left : left - guess;
	const int toAbove = guess > above ? guess - above : above - guess;
	const int toCorner = guess > corner ? guess - corner : corner - guess;

	if (toLeft <= toAbove && toLeft <= toCorner)
		return left;

	if (toAbove <= toCorner)
		return above;

	return corner;
}

uint8_t Restore(uint8_t filter, int raw, int left, int above, int corner)
{
	if (filter == 1)
		return static_cast<uint8_t>(raw + left);

	if (filter == 2)
		return static_cast<uint8_t>(raw + above);

	if (filter == 3)
		return static_cast<uint8_t>(raw + (left + above) / 2);

	if (filter == 4)
		return static_cast<uint8_t>(raw + Paeth(left, above, corner));

	return static_cast<uint8_t>(raw);
}

bool Unfilter(const uint8_t* raw, size_t rawSize, int width, int height, int channels,
	std::vector<uint8_t>& out)
{
	if (!ValidDimensions(width, height) || channels <= 0 || channels > 4)
		return false;

	const uint64_t stride64 = static_cast<uint64_t>(width) * static_cast<uint64_t>(channels);
	const uint64_t need64 = (stride64 + 1) * static_cast<uint64_t>(height);
	const uint64_t out64 = stride64 * static_cast<uint64_t>(height);

	if (stride64 == 0 || need64 > rawSize || out64 > static_cast<uint64_t>(SIZE_MAX))
		return false;

	const size_t stride = static_cast<size_t>(stride64);
	out.assign(static_cast<size_t>(out64), 0);

	for (int row = 0; row < height; ++row)
	{
		const uint8_t filter = raw[static_cast<size_t>(row) * (stride + 1)];

		if (filter > 4)
			return false;

		const uint8_t* const in = &raw[static_cast<size_t>(row) * (stride + 1) + 1];
		uint8_t* const line = &out[static_cast<size_t>(row) * stride];
		const uint8_t* const up = row == 0 ? nullptr : &out[static_cast<size_t>(row - 1) * stride];

		for (size_t i = 0; i < stride; ++i)
		{
			const int left = i >= static_cast<size_t>(channels) ? line[i - channels] : 0;
			const int above = up == nullptr ? 0 : up[i];
			const int corner = up == nullptr || i < static_cast<size_t>(channels)
				? 0 : up[i - channels];

			line[i] = Restore(filter, in[i], left, above, corner);
		}
	}

	return true;
}

struct Pass
{
	int x;
	int y;
	int stepX;
	int stepY;
};

constexpr Pass kAdam7[] = {
	{ 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 },
};

int PassSize(int size, int start, int step)
{
	return size > start ? (size - start + step - 1) / step : 0;
}

size_t PassBytes(const Pass& pass, int width, int height, int channels)
{
	const int columns = PassSize(width, pass.x, pass.stepX);
	const int rows = PassSize(height, pass.y, pass.stepY);

	if (columns == 0 || rows == 0)
		return 0;

	return (static_cast<size_t>(columns) * channels + 1) * rows;
}

size_t InterlacedBytes(int width, int height, int channels)
{
	size_t total = 0;

	for (const Pass& pass : kAdam7)
		total += PassBytes(pass, width, height, channels);

	return total;
}

void Scatter(const std::vector<uint8_t>& lines, const Pass& pass, int width, int height, int channels,
	std::vector<uint8_t>& out)
{
	const int columns = PassSize(width, pass.x, pass.stepX);
	const int rows = PassSize(height, pass.y, pass.stepY);

	for (int row = 0; row < rows; ++row)
	{
		for (int column = 0; column < columns; ++column)
		{
			const size_t to = (static_cast<size_t>(pass.y + row * pass.stepY) * width + pass.x + column * pass.stepX) * channels;
			memcpy(&out[to], &lines[(static_cast<size_t>(row) * columns + column) * channels], static_cast<size_t>(channels));
		}
	}
}

bool Deinterlace(const std::vector<uint8_t>& raw, int width, int height, int channels, std::vector<uint8_t>& out)
{
	if (!ValidDimensions(width, height) || channels <= 0 || channels > 4)
		return false;

	out.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(channels), 0);
	size_t at = 0;

	for (const Pass& pass : kAdam7)
	{
		const size_t bytes = PassBytes(pass, width, height, channels);

		if (bytes == 0)
			continue;

		std::vector<uint8_t> lines;

		if (raw.size() - at < bytes || !Unfilter(&raw[at], bytes, PassSize(width, pass.x, pass.stepX),
			PassSize(height, pass.y, pass.stepY), channels, lines))
		{
			return false;
		}

		Scatter(lines, pass, width, height, channels, out);
		at += bytes;
	}

	return true;
}

void Sample(const uint8_t* pixel, int colour, const std::vector<uint8_t>& palette,
	const std::vector<uint8_t>& clear, uint8_t* out)
{
	if (colour == 3)
	{
		const size_t at = static_cast<size_t>(pixel[0]) * 3;

		out[2] = at + 2 < palette.size() ? palette[at] : 0;
		out[1] = at + 2 < palette.size() ? palette[at + 1] : 0;
		out[0] = at + 2 < palette.size() ? palette[at + 2] : 0;
		out[3] = pixel[0] < clear.size() ? clear[pixel[0]] : 0xff;
		return;
	}

	if (colour == 0 || colour == 4)
	{
		out[0] = pixel[0];
		out[1] = pixel[0];
		out[2] = pixel[0];
		out[3] = colour == 4 ? pixel[1] : 0xff;
		return;
	}

	out[0] = pixel[2];
	out[1] = pixel[1];
	out[2] = pixel[0];
	out[3] = colour == 6 ? pixel[3] : 0xff;
}

bool Expand(const std::vector<uint8_t>& lines, int width, int height, int channels, int colour,
	const std::vector<uint8_t>& palette, const std::vector<uint8_t>& clear,
	std::vector<uint8_t>& out)
{
	if (colour == 3 && palette.empty())
		return false;

	out.assign(static_cast<size_t>(width) * height * 4, 0);

	for (size_t pixel = 0; pixel < static_cast<size_t>(width) * height; ++pixel)
		Sample(&lines[pixel * channels], colour, palette, clear, &out[pixel * 4]);

	return true;
}

void PutBig32(std::vector<uint8_t>& out, uint32_t value)
{
	out.push_back(static_cast<uint8_t>(value >> 24));
	out.push_back(static_cast<uint8_t>(value >> 16));
	out.push_back(static_cast<uint8_t>(value >> 8));
	out.push_back(static_cast<uint8_t>(value));
}

void PutChunk(std::vector<uint8_t>& out, const char* tag, const std::vector<uint8_t>& body)
{
	PutBig32(out, static_cast<uint32_t>(body.size()));

	const size_t tagAt = out.size();
	out.insert(out.end(), tag, tag + 4);
	out.insert(out.end(), body.begin(), body.end());

	PutBig32(out, Deflate::Crc32(&out[tagAt], out.size() - tagAt));
}

std::vector<uint8_t> SubFilteredRgb(int width, int height, const std::vector<uint8_t>& bgra)
{
	const size_t stride = static_cast<size_t>(width) * 3;
	std::vector<uint8_t> raw((stride + 1) * height);

	for (int row = 0; row < height; ++row)
	{
		uint8_t* const line = &raw[row * (stride + 1)];
		const uint8_t* const pixels = &bgra[static_cast<size_t>(row) * width * 4];

		line[0] = 1;

		for (int x = 0; x < width; ++x)
		{
			for (int channel = 0; channel < 3; ++channel)
			{
				const uint8_t value = pixels[x * 4 + 2 - channel];
				const uint8_t left = x == 0 ? 0 : pixels[(x - 1) * 4 + 2 - channel];

				line[1 + x * 3 + channel] = static_cast<uint8_t>(value - left);
			}
		}
	}

	return raw;
}

struct Raster
{
	std::vector<uint8_t> lines;
	std::vector<uint8_t> palette;
	std::vector<uint8_t> clear;
	int width = 0;
	int height = 0;
	int colour = -1;
	int channels = 0;
	bool interlaced = false;
};

bool Parse(const std::vector<uint8_t>& blob, Raster& out)
{
	if (blob.size() < kSignature + kChunkFrame + kHeaderBody ||
		memcmp(blob.data(), kMagic, kSignature) != 0)
	{
		return false;
	}

	std::vector<uint8_t> stream;
	size_t at = kSignature;

	while (blob.size() - at >= kChunkFrame)
	{
		const uint32_t rawLength = Big32(blob, at);
		const size_t body = at + 8;

		if (rawLength > 0x7fffffffu || rawLength > blob.size() - body ||
			blob.size() - body - rawLength < 4)
		{
			return false;
		}

		const size_t length = static_cast<size_t>(rawLength);
		const uint8_t* const tag = &blob[at + 4];

		if (memcmp(tag, "IEND", 4) == 0)
			break;

		if (memcmp(tag, "IHDR", 4) == 0)
		{
			if (length < kHeaderBody || blob[body + 8] != 8 || blob[body + 12] > 1)
				return false;

			out.interlaced = blob[body + 12] == 1;

			out.width = static_cast<int>(Big32(blob, body));
			out.height = static_cast<int>(Big32(blob, body + 4));
			out.colour = blob[body + 9];

			if (!ValidDimensions(out.width, out.height))
				return false;
		}
		else if (memcmp(tag, "PLTE", 4) == 0)
		{
			if (length > 768)
				return false;

			out.palette.assign(blob.begin() + body, blob.begin() + body + length);
		}
		else if (memcmp(tag, "tRNS", 4) == 0)
		{
			if (length > 256)
				return false;

			out.clear.assign(blob.begin() + body, blob.begin() + body + length);
		}
		else if (memcmp(tag, "IDAT", 4) == 0)
		{
			if (kMaxStreamBytes - stream.size() < length)
				return false;

			stream.insert(stream.end(), blob.begin() + body, blob.begin() + body + length);
		}

		at = body + length + 4;
	}

	out.channels = ChannelsOf(out.colour);

	if (!ValidDimensions(out.width, out.height) || out.channels == 0 ||
		stream.size() < kZlibHeader + kZlibTrailer)
	{
		return false;
	}

	const uint8_t cmf = stream[0];
	const uint8_t flg = stream[1];

	if ((cmf & 0x0f) != 8 || ((static_cast<unsigned>(cmf) * 256u + flg) % 31u) != 0 || (flg & 0x20) != 0)
		return false;

	const size_t expected = out.interlaced ? InterlacedBytes(out.width, out.height, out.channels)
		: (static_cast<size_t>(out.width) * out.channels + 1) * static_cast<size_t>(out.height);
	std::vector<uint8_t> raw;

	if (!Deflate::Inflate(stream.data() + kZlibHeader, stream.size() - kZlibHeader - kZlibTrailer,
		raw, expected, expected))
	{
		return false;
	}

	if (raw.size() != expected)
		return false;

	if (out.interlaced)
		return Deinterlace(raw, out.width, out.height, out.channels, out.lines);

	return Unfilter(raw.data(), raw.size(), out.width, out.height, out.channels, out.lines);
}

}

bool PngImage::Decode(const std::vector<uint8_t>& blob, int& outWidth, int& outHeight,
	std::vector<uint8_t>& outBgra)
{
	Raster raster;

	if (!Parse(blob, raster))
		return false;

	if (!Expand(raster.lines, raster.width, raster.height, raster.channels, raster.colour,
		raster.palette, raster.clear, outBgra))
	{
		return false;
	}

	outWidth = raster.width;
	outHeight = raster.height;

	return true;
}

bool PngImage::DecodeIndices(const std::vector<uint8_t>& blob, int& outWidth, int& outHeight,
	std::vector<uint8_t>& outIndices)
{
	Raster raster;

	if (!Parse(blob, raster) || raster.colour != 3)
		return false;

	outIndices.swap(raster.lines);
	outWidth = raster.width;
	outHeight = raster.height;

	return true;
}

bool PngImage::Encode(int width, int height, const std::vector<uint8_t>& bgra, std::vector<uint8_t>& outPng)
{
	if (!ValidDimensions(width, height) || bgra.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 4)
		return false;

	const std::vector<uint8_t> raw = SubFilteredRgb(width, height, bgra);

	std::vector<uint8_t> stream;
	if (!Deflate::Zlib(raw.data(), raw.size(), stream))
		return false;

	std::vector<uint8_t> header;
	PutBig32(header, static_cast<uint32_t>(width));
	PutBig32(header, static_cast<uint32_t>(height));
	header.insert(header.end(), { 8, 2, 0, 0, 0 });

	outPng.assign(kMagic, kMagic + kSignature);
	PutChunk(outPng, "IHDR", header);
	PutChunk(outPng, "IDAT", stream);
	PutChunk(outPng, "IEND", {});

	return true;
}
