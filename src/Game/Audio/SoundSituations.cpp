#include "Game/Audio/SoundSituations.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace {

constexpr const char* kOpening = "se[\"";
constexpr const char* kClosing = "\"]";
constexpr const char* kVariants[] = { u8"１", u8"２" };

std::string WithoutComments(const std::string& text)
{
	std::string out;
	out.reserve(text.size());

	size_t at = 0;

	while (at < text.size())
	{
		if (text.compare(at, 2, "//") == 0)
		{
			at = std::min(text.find('\n', at), text.size());
			continue;
		}

		if (text.compare(at, 2, "/*") == 0)
		{
			const size_t end = text.find("*/", at + 2);
			at = end == std::string::npos ? text.size() : end + 2;
			continue;
		}

		out.push_back(text[at++]);
	}

	return out;
}

std::string WithoutVariant(const std::string& name)
{
	for (const char* variant : kVariants)
	{
		const size_t length = strlen(variant);

		if (name.size() > length && name.compare(name.size() - length, length, variant) == 0)
			return name.substr(0, name.size() - length);
	}

	return name;
}

char LastBefore(const std::string& text, size_t from, size_t at)
{
	while (at > from)
	{
		const char c = text[--at];

		if (isspace(static_cast<unsigned char>(c)) == 0)
			return c;
	}

	return 0;
}

bool ReadSlots(const std::string& text, size_t from, size_t to, std::vector<int>& out)
{
	out.clear();

	for (size_t at = from; at < to;)
	{
		const unsigned char c = static_cast<unsigned char>(text[at]);

		if (isspace(c) != 0 || c == ',')
		{
			++at;
			continue;
		}

		if (isdigit(c) == 0)
			return false;

		char* end = nullptr;
		out.push_back(static_cast<int>(strtol(text.c_str() + at, &end, 10)));
		at = static_cast<size_t>(end - text.c_str());
	}

	return !out.empty();
}

struct Gathered
{
	SoundSituations::Table table;
	std::map<int, bool> common;
};

void Note(Gathered& gathered, const std::string& name, const std::vector<int>& slots, bool rival)
{
	for (int slot : slots)
	{
		std::vector<std::string>& names = gathered.table[slot].names;

		if (std::find(names.begin(), names.end(), name) == names.end())
			names.push_back(name);

		if (!rival)
			gathered.common[slot] = true;
	}
}

void ReadBody(const std::string& text, size_t from, size_t to, const std::string& name,
	Gathered& gathered)
{
	std::vector<int> slots;

	for (size_t open = text.find('[', from); open < to; open = text.find('[', open + 1))
	{
		const size_t close = text.find(']', open);

		if (close == std::string::npos || close >= to)
			return;

		if (LastBefore(text, from, open) != '=' || !ReadSlots(text, open + 1, close, slots))
			continue;

		const size_t equals = text.rfind('=', open);
		Note(gathered, name, slots, LastBefore(text, from, equals) == ']');
	}
}

}

SoundSituations::Table SoundSituations::Parse(const std::string& source)
{
	const std::string text = WithoutComments(source);
	Gathered gathered;

	size_t at = text.find(kOpening);

	while (at != std::string::npos)
	{
		const size_t start = at + strlen(kOpening);
		const size_t end = text.find(kClosing, start);

		if (end == std::string::npos)
			break;

		at = text.find(kOpening, end);
		ReadBody(text, end + strlen(kClosing), std::min(at, text.size()),
			WithoutVariant(text.substr(start, end - start)), gathered);
	}

	for (auto& entry : gathered.table)
		entry.second.matchup = gathered.common.find(entry.first) == gathered.common.end();

	return gathered.table;
}

SoundSituations::Uses SoundSituations::Of(const Table& table, int slot)
{
	const auto found = table.find(slot);
	return found == table.end() ? Uses() : found->second;
}
