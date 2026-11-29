#include "Game/Audio/VoiceBatch.h"

#include <algorithm>
#include <cctype>

namespace {

bool IsDigit(char c)
{
	return std::isdigit(static_cast<unsigned char>(c)) != 0;
}

char Lower(char c)
{
	return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

std::string FileName(const std::string& path)
{
	const size_t slash = path.find_last_of("\\/");
	return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string StemOf(const std::string& path)
{
	const std::string name = FileName(path);
	const size_t dot = name.find_last_of('.');
	return dot == std::string::npos ? name : name.substr(0, dot);
}

bool SameNoCase(const std::string& left, const std::string& right)
{
	if (left.size() != right.size())
		return false;

	for (size_t i = 0; i < left.size(); ++i)
	{
		if (Lower(left[i]) != Lower(right[i]))
			return false;
	}

	return true;
}

size_t NumberEnd(const std::string& text, size_t start)
{
	size_t end = start;

	while (end < text.size() && IsDigit(text[end]))
		++end;

	return end;
}

int CompareNumbers(const std::string& left, size_t& i, const std::string& right, size_t& j)
{
	const size_t leftEnd = NumberEnd(left, i);
	const size_t rightEnd = NumberEnd(right, j);

	while (i < leftEnd - 1 && left[i] == '0')
		++i;

	while (j < rightEnd - 1 && right[j] == '0')
		++j;

	const size_t leftDigits = leftEnd - i;
	const size_t rightDigits = rightEnd - j;

	if (leftDigits != rightDigits)
		return leftDigits < rightDigits ? -1 : 1;

	const int order = left.compare(i, leftDigits, right, j, rightDigits);
	i = leftEnd;
	j = rightEnd;
	return order;
}

int FindLine(const std::vector<std::string>& lineStems, const std::vector<bool>& taken, const std::string& stem)
{
	for (size_t line = 0; line < lineStems.size(); ++line)
	{
		if (!taken[line] && SameNoCase(lineStems[line], stem))
			return static_cast<int>(line);
	}

	return -1;
}

}

bool VoiceBatch::NaturalLess(const std::string& left, const std::string& right)
{
	size_t i = 0;
	size_t j = 0;

	while (i < left.size() && j < right.size())
	{
		if (IsDigit(left[i]) && IsDigit(right[j]))
		{
			const int order = CompareNumbers(left, i, right, j);

			if (order != 0)
				return order < 0;

			continue;
		}

		const char a = Lower(left[i]);
		const char b = Lower(right[j]);

		if (a != b)
			return a < b;

		++i;
		++j;
	}

	return left.size() - i < right.size() - j;
}

VoiceBatch::Plan VoiceBatch::Match(const std::vector<std::string>& lineStems, const std::vector<std::string>& files)
{
	Plan plan;
	std::vector<bool> taken(lineStems.size(), false);
	std::vector<std::string> unnamed;

	for (const std::string& file : files)
	{
		const int line = FindLine(lineStems, taken, StemOf(file));

		if (line < 0)
		{
			unnamed.push_back(file);
			continue;
		}

		taken[static_cast<size_t>(line)] = true;
		plan.pairs.push_back({ line, file });
	}

	std::stable_sort(unnamed.begin(), unnamed.end(), [](const std::string& left, const std::string& right)
	{
		return NaturalLess(FileName(left), FileName(right));
	});

	size_t next = 0;

	for (size_t line = 0; line < lineStems.size() && next < unnamed.size(); ++line)
	{
		if (taken[line])
			continue;

		taken[line] = true;
		plan.pairs.push_back({ static_cast<int>(line), unnamed[next++] });
	}

	plan.unusedFiles = static_cast<int>(unnamed.size() - next);
	plan.untouchedLines = static_cast<int>(std::count(taken.begin(), taken.end(), false));

	std::sort(plan.pairs.begin(), plan.pairs.end(), [](const Pair& left, const Pair& right)
	{
		return left.line < right.line;
	});

	return plan;
}
