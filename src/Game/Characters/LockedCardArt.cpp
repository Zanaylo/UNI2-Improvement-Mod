#include "Game/Characters/LockedCardArt.h"

#include "Screens/PatEdit.h"

#include <cstdio>
#include <map>
#include <sstream>

namespace {

constexpr int kMostCharacters = 100;
constexpr int kFrames = 4;
constexpr int kLastFrame = kFrames - 1;
constexpr const char* kIconKey = "icon";
constexpr const char* kLockedKey = "hiddun_icon";
constexpr const char* kLocked = "h";
constexpr const char* kOpen = "";

std::string PatternName(int character, int frame, const char* variant)
{
	char name[32] = {};
	sprintf_s(name, "icon_chr%03d_%03d%s", character, frame, variant);
	return name;
}

std::string ValueOf(const std::string& line, const char* key)
{
	const size_t split = line.find('=');

	if (split == std::string::npos)
		return std::string();

	const auto trimmed = [](const std::string& text) {
		const size_t first = text.find_first_not_of(" \t\r");
		return first == std::string::npos
			? std::string() : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
	};

	return trimmed(line.substr(0, split)) == key ? trimmed(line.substr(split + 1)) : std::string();
}

std::vector<std::string> LinesOf(const std::string& text)
{
	std::vector<std::string> lines;
	std::istringstream stream(text);
	std::string line;

	while (std::getline(stream, line))
		lines.push_back(line);

	return lines;
}

int FaceOf(const std::vector<uint8_t>& pat, const PatEdit::Layout& layout, int character)
{
	const PatEdit::Pattern* const first = PatEdit::FindPattern(layout, PatternName(character, 0, kOpen));

	if (first == nullptr)
		return -1;

	const std::vector<int> parts = PatEdit::PartsOf(pat, *first);
	return parts.size() == 1 ? parts.front() : -1;
}

bool HasLockedCard(const PatEdit::Layout& layout, int character)
{
	return PatEdit::FindPattern(layout, PatternName(character, kLastFrame, kLocked)) != nullptr;
}

int Template(const std::vector<uint8_t>& pat, const PatEdit::Layout& layout)
{
	for (int character = 0; character < kMostCharacters; ++character)
	{
		if (HasLockedCard(layout, character) && FaceOf(pat, layout, character) >= 0)
			return character;
	}

	return -1;
}

}

std::string LockedCardArt::WithLockedNames(const std::string& layout)
{
	const std::vector<std::string> lines = LinesOf(layout);
	const std::string newline = layout.find("\r\n") != std::string::npos ? "\r\n" : "\n";
	std::string out;

	for (size_t i = 0; i < lines.size(); ++i)
	{
		out += lines[i] + "\n";

		const std::string icon = ValueOf(lines[i], kIconKey);
		const bool named = i + 1 < lines.size() && !ValueOf(lines[i + 1], kLockedKey).empty();

		if (!icon.empty() && !named)
			out += std::string(kLockedKey) + " = " + icon + newline;
	}

	return out;
}

bool LockedCardArt::WithLockedCards(const std::vector<uint8_t>& pat, std::vector<uint8_t>& out)
{
	PatEdit::Layout layout;

	if (!PatEdit::Survey(pat, layout))
		return false;

	const int lender = Template(pat, layout);

	if (lender < 0)
		return false;

	const int lentFace = FaceOf(pat, layout, lender);
	int nextIndex = PatEdit::NextPatternIndex(layout);
	PatEdit::Additions additions;

	for (int character = 0; character < kMostCharacters; ++character)
	{
		const int face = FaceOf(pat, layout, character);

		if (face < 0 || HasLockedCard(layout, character))
			continue;

		for (int frame = 0; frame < kFrames; ++frame)
		{
			const PatEdit::Pattern* const source = PatEdit::FindPattern(layout, PatternName(lender, frame, kLocked));

			if (source == nullptr)
				return false;

			const std::vector<uint8_t> card = PatEdit::ClonePattern(pat, *source, nextIndex++,
				PatternName(character, frame, kLocked), std::map<int, int>{ { lentFace, face } });
			additions.patterns.insert(additions.patterns.end(), card.begin(), card.end());
		}
	}

	if (additions.patterns.empty())
		return false;

	out = PatEdit::Rebuild(pat, layout, additions);
	return true;
}
