#include "Game/Patches/ScriptConstants.h"

#include <cctype>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace {

constexpr const char* kKeyword = "const";

using Constant = std::pair<std::string, std::string>;

size_t EndOfText(const std::string& text, size_t at)
{
	for (++at; at < text.size() && text[at] != '"' && text[at] != '\n'; ++at)
	{
		if (text[at] == '\\')
			++at;
	}

	return at < text.size() ? at + 1 : text.size();
}

std::string WithoutComments(const std::string& text)
{
	std::string out;
	out.reserve(text.size());

	for (size_t at = 0; at < text.size();)
	{
		size_t end = at + 1;

		if (text[at] == '"')
		{
			end = EndOfText(text, at);
			out.append(text, at, end - at);
			at = end;
			continue;
		}

		if (text.compare(at, 2, "//") == 0)
		{
			end = text.find('\n', at);
			at = end == std::string::npos ? text.size() : end;
			continue;
		}

		if (text.compare(at, 2, "/*") == 0)
		{
			end = text.find("*/", at + 2);
			at = end == std::string::npos ? text.size() : end + 2;
			continue;
		}

		out += text[at];
		at = end;
	}

	return out;
}

bool IsSpace(char c)
{
	return isspace(static_cast<unsigned char>(c)) != 0;
}

std::string Trimmed(const std::string& text, size_t from, size_t to)
{
	while (from < to && IsSpace(text[from]))
		++from;

	while (to > from && IsSpace(text[to - 1]))
		--to;

	return text.substr(from, to - from);
}

bool ParseLine(const std::string& line, Constant& out)
{
	const size_t keyword = strlen(kKeyword);

	if (line.compare(0, keyword, kKeyword) != 0 || line.size() <= keyword || !IsSpace(line[keyword]))
		return false;

	const size_t equals = line.find('=');

	if (equals == std::string::npos)
		return false;

	size_t end = equals + 1;

	while (end < line.size() && line[end] != ';')
		end = line[end] == '"' ? EndOfText(line, end) : end + 1;

	if (end >= line.size())
		return false;

	out.first = Trimmed(line, keyword, equals);
	out.second = Trimmed(line, equals + 1, end);

	return !out.first.empty() && !out.second.empty();
}

std::vector<Constant> Parse(const std::string& script)
{
	const std::string text = WithoutComments(script);
	std::vector<Constant> out;

	for (size_t at = 0; at < text.size();)
	{
		const size_t found = text.find('\n', at);
		const size_t end = found == std::string::npos ? text.size() : found;
		Constant constant;

		if (ParseLine(Trimmed(text, at, end), constant))
			out.push_back(std::move(constant));

		at = end + 1;
	}

	return out;
}

}

std::string ScriptConstants::Missing(const std::vector<std::string>& wanted, const std::vector<std::string>& held)
{
	std::unordered_set<std::string> known;

	for (const std::string& script : held)
	{
		for (Constant& constant : Parse(script))
			known.insert(std::move(constant.first));
	}

	std::string out;

	for (const std::string& script : wanted)
	{
		for (const Constant& constant : Parse(script))
		{
			if (known.insert(constant.first).second)
				out += std::string(kKeyword) + " " + constant.first + " = " + constant.second + ";\n";
		}
	}

	return out;
}
