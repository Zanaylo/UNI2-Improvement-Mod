#include "Core/Formats/Base64.h"

namespace {

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr int kNotBase64 = -1;
constexpr int kSkipped = -2;
constexpr int kBitsPerChar = 6;
constexpr int kByteBits = 8;

int ValueOf(char c)
{
	if (c >= 'A' && c <= 'Z')
		return c - 'A';

	if (c >= 'a' && c <= 'z')
		return c - 'a' + 26;

	if (c >= '0' && c <= '9')
		return c - '0' + 52;

	if (c == '+' || c == '-')
		return 62;

	if (c == '/' || c == '_')
		return 63;

	if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '=')
		return kSkipped;

	return kNotBase64;
}

}

std::string Base64::Encode(const std::vector<uint8_t>& data)
{
	std::string out;
	out.reserve((data.size() + 2) / 3 * 4);

	size_t i = 0;

	for (; i + 2 < data.size(); i += 3)
	{
		const uint32_t block = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2];
		out += kAlphabet[(block >> 18) & 63];
		out += kAlphabet[(block >> 12) & 63];
		out += kAlphabet[(block >> 6) & 63];
		out += kAlphabet[block & 63];
	}

	const size_t left = data.size() - i;

	if (left == 0)
		return out;

	const uint32_t block = (data[i] << 16) | (left == 2 ? data[i + 1] << 8 : 0);
	out += kAlphabet[(block >> 18) & 63];
	out += kAlphabet[(block >> 12) & 63];
	out += left == 2 ? kAlphabet[(block >> 6) & 63] : '=';
	out += '=';
	return out;
}

bool Base64::Decode(const std::string& text, std::vector<uint8_t>& out)
{
	out.clear();

	uint32_t buffer = 0;
	int bits = 0;
	int symbols = 0;

	for (const char c : text)
	{
		const int value = ValueOf(c);

		if (value == kSkipped)
			continue;

		if (value == kNotBase64)
			return false;

		buffer = (buffer << kBitsPerChar) | static_cast<uint32_t>(value);
		bits += kBitsPerChar;
		++symbols;

		if (bits < kByteBits)
			continue;

		bits -= kByteBits;
		out.push_back(static_cast<uint8_t>((buffer >> bits) & 0xff));
	}

	return symbols % 4 != 1;
}
