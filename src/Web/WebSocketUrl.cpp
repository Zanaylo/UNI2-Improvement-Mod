#include "Web/WebSocketUrl.h"

#include <cctype>

namespace {

constexpr char kSecureScheme[] = "wss://";
constexpr char kPlainScheme[] = "ws://";
constexpr uint16_t kSecurePort = 443;
constexpr uint16_t kPlainPort = 80;
constexpr unsigned long kMaxPort = 65535;
constexpr size_t kMaxPortDigits = 5;

bool StartsWithNoCase(const std::string& text, const char* prefix)
{
	for (size_t i = 0; prefix[i] != '\0'; ++i)
	{
		if (i >= text.size())
			return false;

		if (std::tolower(static_cast<unsigned char>(text[i])) != prefix[i])
			return false;
	}

	return true;
}

bool ParsePort(const std::string& digits, uint16_t& out)
{
	if (digits.empty() || digits.size() > kMaxPortDigits)
		return false;

	unsigned long value = 0;

	for (const char c : digits)
	{
		if (!std::isdigit(static_cast<unsigned char>(c)))
			return false;

		value = value * 10 + static_cast<unsigned long>(c - '0');
	}

	if (value == 0 || value > kMaxPort)
		return false;

	out = static_cast<uint16_t>(value);
	return true;
}

bool SplitAuthority(const std::string& authority, WebSocketUrl::Target& out)
{
	if (authority.find('@') != std::string::npos || authority.find('\\') != std::string::npos)
		return false;

	const size_t colon = authority.find(':');
	out.host = authority.substr(0, colon);

	if (out.host.empty())
		return false;

	if (colon == std::string::npos)
		return true;

	return ParsePort(authority.substr(colon + 1), out.port);
}

bool HasIllegalChars(const std::string& url)
{
	for (const char c : url)
	{
		const unsigned char u = static_cast<unsigned char>(c);

		if (u <= 0x20 || u == 0x7f || c == '#')
			return true;
	}

	return false;
}

}

bool WebSocketUrl::Parse(const std::string& url, Target& out)
{
	out = Target();

	if (url.empty() || HasIllegalChars(url))
		return false;

	size_t schemeLength = 0;

	if (StartsWithNoCase(url, kSecureScheme))
	{
		out.secure = true;
		out.port = kSecurePort;
		schemeLength = sizeof(kSecureScheme) - 1;
	}
	else if (StartsWithNoCase(url, kPlainScheme))
	{
		out.port = kPlainPort;
		schemeLength = sizeof(kPlainScheme) - 1;
	}
	else
	{
		return false;
	}

	const size_t pathStart = url.find_first_of("/?", schemeLength);
	const std::string authority = url.substr(schemeLength, pathStart - schemeLength);

	if (!SplitAuthority(authority, out))
		return false;

	if (pathStart == std::string::npos)
	{
		out.path = "/";
		return true;
	}

	out.path = url[pathStart] == '?' ? "/" + url.substr(pathStart) : url.substr(pathStart);
	return true;
}
