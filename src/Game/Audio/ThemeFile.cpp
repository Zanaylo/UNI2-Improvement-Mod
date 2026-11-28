#include "Game/Audio/ThemeFile.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace {

enum class Section
{
	None,
	Theme,
	Map,
	Loops,
	Other,
};

constexpr char kNewline[] = "\r\n";

std::string Trimmed(const std::string& text)
{
	size_t first = 0;
	size_t last = text.size();

	while (first < last && isspace(static_cast<unsigned char>(text[first])))
		++first;

	while (last > first && isspace(static_cast<unsigned char>(text[last - 1])))
		--last;

	return text.substr(first, last - first);
}

bool SameText(const std::string& left, const std::string& right)
{
	return left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin(), [](char a, char b) {
		return tolower(static_cast<unsigned char>(a)) == tolower(static_cast<unsigned char>(b));
	});
}

Section SectionNamed(const std::string& name)
{
	if (SameText(name, "Theme"))
		return Section::Theme;

	if (SameText(name, "Map"))
		return Section::Map;

	if (SameText(name, "Loops"))
		return Section::Loops;

	return Section::Other;
}

bool SplitPair(const std::string& line, std::string& outKey, std::string& outValue)
{
	const size_t equals = line.find('=');

	if (equals == std::string::npos)
		return false;

	outKey = Trimmed(line.substr(0, equals));
	outValue = Trimmed(line.substr(equals + 1));
	return !outKey.empty();
}

void ReadThemeLine(ThemeFile::Theme& theme, const std::string& line)
{
	std::string key;
	std::string value;

	if (!SplitPair(line, key, value))
	{
		theme.themeExtra.push_back(line);
		return;
	}

	if (SameText(key, "Name"))
		theme.name = value;
	else if (SameText(key, "Author"))
		theme.author = value;
	else if (SameText(key, "Notes"))
		theme.notes = value;
	else
		theme.themeExtra.push_back(line);
}

void ReadMapLine(ThemeFile::Theme& theme, const std::string& line)
{
	std::string key;
	std::string value;

	if (SplitPair(line, key, value) && !value.empty())
		theme.map.push_back({ atoi(key.c_str()), value });
}

void ReadLoopLine(ThemeFile::Theme& theme, const std::string& line)
{
	std::string key;
	std::string value;

	if (SplitPair(line, key, value))
		theme.loops.push_back({ key, atof(value.c_str()) });
}

std::vector<ThemeFile::Entry>::iterator FindEntry(ThemeFile::Theme& theme, const std::string& ref)
{
	return std::find_if(theme.map.begin(), theme.map.end(),
		[&ref](const ThemeFile::Entry& entry) { return SameText(entry.ref, ref); });
}

bool SceneTaken(const ThemeFile::Theme& theme, int scene)
{
	return std::any_of(theme.map.begin(), theme.map.end(),
		[scene](const ThemeFile::Entry& entry) { return entry.scene == scene; });
}

void AppendPair(std::string& text, const std::string& key, const std::string& value)
{
	text += key;
	text += " = ";
	text += value;
	text += kNewline;
}

}

ThemeFile::Theme ThemeFile::Parse(const std::string& text)
{
	Theme theme;
	Section section = Section::None;
	size_t start = 0;

	while (start <= text.size())
	{
		size_t end = text.find('\n', start);

		if (end == std::string::npos)
			end = text.size();

		const std::string line = Trimmed(text.substr(start, end - start));
		start = end + 1;

		if (line.empty())
			continue;

		if (line.front() == '[' && line.back() == ']')
		{
			section = SectionNamed(line.substr(1, line.size() - 2));

			if (section == Section::Other)
				theme.otherSections.push_back(line);

			continue;
		}

		switch (section)
		{
		case Section::Theme:
			ReadThemeLine(theme, line);
			break;
		case Section::Map:
			ReadMapLine(theme, line);
			break;
		case Section::Loops:
			ReadLoopLine(theme, line);
			break;
		default:
			theme.otherSections.push_back(line);
			break;
		}
	}

	return theme;
}

std::string ThemeFile::Serialize(const Theme& theme)
{
	std::string text = std::string("[Theme]") + kNewline;
	AppendPair(text, "Name", theme.name);

	if (!theme.author.empty())
		AppendPair(text, "Author", theme.author);

	if (!theme.notes.empty())
		AppendPair(text, "Notes", theme.notes);

	for (const std::string& line : theme.themeExtra)
		text += line + kNewline;

	text += std::string(kNewline) + "[Map]" + kNewline;

	for (const Entry& entry : theme.map)
		AppendPair(text, std::to_string(entry.scene), entry.ref);

	if (!theme.loops.empty())
		text += std::string(kNewline) + "[Loops]" + kNewline;

	for (const Loop& loop : theme.loops)
	{
		char seconds[32] = {};
		sprintf_s(seconds, "%.3f", loop.seconds);
		AppendPair(text, loop.ref, seconds);
	}

	for (const std::string& line : theme.otherSections)
	{
		if (line.front() == '[')
			text += kNewline;

		text += line + kNewline;
	}

	return text;
}

int ThemeFile::SceneOf(const Theme& theme, const std::string& ref)
{
	for (const Entry& entry : theme.map)
	{
		if (SameText(entry.ref, ref))
			return entry.scene;
	}

	return -1;
}

bool ThemeFile::Add(Theme& theme, const std::string& ref, const std::vector<int>& scenes)
{
	if (SceneOf(theme, ref) >= 0)
		return false;

	for (int scene : scenes)
	{
		if (SceneTaken(theme, scene))
			continue;

		theme.map.push_back({ scene, ref });
		return true;
	}

	return false;
}

bool ThemeFile::Remove(Theme& theme, const std::string& ref)
{
	const auto entry = FindEntry(theme, ref);

	if (entry == theme.map.end())
		return false;

	theme.map.erase(entry);
	theme.loops.erase(std::remove_if(theme.loops.begin(), theme.loops.end(),
		[&ref](const Loop& loop) { return SameText(loop.ref, ref); }), theme.loops.end());
	return true;
}

bool ThemeFile::SetScene(Theme& theme, const std::string& ref, int scene)
{
	const auto entry = FindEntry(theme, ref);

	if (entry == theme.map.end())
		return false;

	for (Entry& other : theme.map)
	{
		if (other.scene == scene)
			other.scene = entry->scene;
	}

	entry->scene = scene;
	return true;
}

void ThemeFile::SetLoop(Theme& theme, const std::string& ref, double seconds)
{
	for (Loop& loop : theme.loops)
	{
		if (!SameText(loop.ref, ref))
			continue;

		loop.seconds = seconds;
		return;
	}

	theme.loops.push_back({ ref, seconds });
}
