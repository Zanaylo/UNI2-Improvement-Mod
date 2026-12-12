#include "Game/Characters/ScriptCapacity.h"

#include <cctype>
#include <cstring>
#include <functional>
#include <vector>

namespace {

constexpr const char* kLocal = "local";
constexpr const char* const kCapacityNames[] = { "chrcount", "CHRMAX" };

struct Declaration
{
	size_t digits;
	size_t length;
	int value;
};

bool IsBlank(char letter)
{
	return letter == ' ' || letter == '\t';
}

bool IsDigit(char letter)
{
	return isdigit(static_cast<unsigned char>(letter)) != 0;
}

size_t SkipBlanks(const std::string& text, size_t at, size_t end)
{
	while (at < end && IsBlank(text[at]))
		++at;

	return at;
}

bool Expect(const std::string& text, size_t& at, size_t end, const char* word)
{
	const size_t length = strlen(word);

	if (at + length > end || text.compare(at, length, word) != 0)
		return false;

	at += length;
	return true;
}

bool MatchCapacityName(const std::string& text, size_t& at, size_t end)
{
	for (const char* name : kCapacityNames)
	{
		size_t after = at;

		if (!Expect(text, after, end, name))
			continue;

		if (after < end && (isalnum(static_cast<unsigned char>(text[after])) != 0 || text[after] == '_'))
			continue;

		at = after;
		return true;
	}

	return false;
}

bool ReadDeclaration(const std::string& text, size_t begin, size_t end, Declaration& out)
{
	size_t at = SkipBlanks(text, begin, end);

	if (!Expect(text, at, end, kLocal) || at >= end || !IsBlank(text[at]))
		return false;

	at = SkipBlanks(text, at, end);

	if (!MatchCapacityName(text, at, end))
		return false;

	at = SkipBlanks(text, at, end);

	if (!Expect(text, at, end, "="))
		return false;

	at = SkipBlanks(text, at, end);

	const size_t digits = at;
	int value = 0;

	while (at < end && IsDigit(text[at]))
		value = value * 10 + (text[at++] - '0');

	if (at == digits)
		return false;

	out = { digits, at - digits, value };
	return true;
}

void ForEachDeclaration(const std::string& text, const std::function<void(const Declaration&)>& visit)
{
	for (size_t begin = 0; begin < text.size();)
	{
		const size_t feed = text.find('\n', begin);
		const size_t end = feed == std::string::npos ? text.size() : feed;

		Declaration declaration = {};

		if (ReadDeclaration(text, begin, end, declaration))
			visit(declaration);

		begin = end + 1;
	}
}

}

int ScriptCapacity::Capacity(const std::string& script)
{
	int smallest = kNone;

	ForEachDeclaration(script, [&smallest](const Declaration& declaration) {
		if (smallest == kNone || declaration.value < smallest)
			smallest = declaration.value;
	});

	return smallest;
}

std::string ScriptCapacity::Raise(const std::string& script, int capacity)
{
	std::vector<Declaration> low;

	ForEachDeclaration(script, [&low, capacity](const Declaration& declaration) {
		if (declaration.value < capacity)
			low.push_back(declaration);
	});

	std::string raised = script;
	const std::string value = std::to_string(capacity);

	for (size_t i = low.size(); i-- > 0;)
		raised.replace(low[i].digits, low[i].length, value);

	return raised;
}
