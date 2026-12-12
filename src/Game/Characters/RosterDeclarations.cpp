#include "Game/Characters/RosterDeclarations.h"

#include "Core/Config/IniDocument.h"
#include "Game/Characters/CharaSlots.h"

#include <cctype>
#include <cstdlib>
#include <map>
#include <set>

namespace {

constexpr const char* kPrefix = "chr";
constexpr size_t kPrefixLength = 3;
constexpr size_t kDigits = 3;

bool SectionNumber(const std::string& section, int& out)
{
	if (section.size() != kPrefixLength + kDigits || _strnicmp(section.c_str(), kPrefix, kPrefixLength) != 0)
		return false;

	int number = 0;

	for (size_t at = kPrefixLength; at < section.size(); ++at)
	{
		if (isdigit(static_cast<unsigned char>(section[at])) == 0)
			return false;

		number = number * 10 + (section[at] - '0');
	}

	out = number;
	return true;
}

std::optional<int> OptionalInt(const IniDocument& ini, const std::string& section, const char* key)
{
	std::string value;

	if (!ini.Find(section, key, value) || value.empty())
		return std::nullopt;

	char* end = nullptr;
	const long parsed = strtol(value.c_str(), &end, 10);

	if (end == value.c_str())
		return std::nullopt;

	return static_cast<int>(parsed);
}

std::string Text(const IniDocument& ini, const std::string& section, const char* key)
{
	std::string value;
	ini.Find(section, key, value);
	return value;
}

RosterDeclarations::Character Read(const IniDocument& ini, const std::string& section, int number)
{
	RosterDeclarations::Character character;
	character.number = number;
	character.name = Text(ini, section, "Name");
	character.stage = OptionalInt(ini, section, "Stage").value_or(character.stage);
	character.music = OptionalInt(ini, section, "Music").value_or(character.music);
	character.order = OptionalInt(ini, section, "Order");
	character.drawType = OptionalInt(ini, section, "DrawType");
	character.row = OptionalInt(ini, section, "Row");
	character.iconX = OptionalInt(ini, section, "IconX");
	character.iconY = OptionalInt(ini, section, "IconY");
	character.icon = Text(ini, section, "Icon");
	character.hiddenIcon = Text(ini, section, "HiddenIcon");

	if (character.name.empty())
		character.name = CharaSlots::FolderName(number);

	return character;
}

}

std::vector<RosterDeclarations::Character> RosterDeclarations::Parse(const std::string& modIni)
{
	const IniDocument ini = IniDocument::Parse(modIni);
	std::vector<Character> characters;

	for (const std::string& section : ini.SectionNames())
	{
		int number = 0;

		if (SectionNumber(section, number))
			characters.push_back(Read(ini, section, number));
	}

	return characters;
}

RosterDeclarations::Claims RosterDeclarations::Claim(const std::vector<std::vector<Character>>& packsTopDown,
	const std::vector<int>& gameNumbers)
{
	const std::set<int> owned(gameNumbers.begin(), gameNumbers.end());
	std::map<int, int> holders;
	Claims claims;

	for (size_t pack = 0; pack < packsTopDown.size(); ++pack)
	{
		const int packIndex = static_cast<int>(pack);

		for (const Character& character : packsTopDown[pack])
		{
			const int number = character.number;

			if (!CharaSlots::IsSlot(number))
			{
				claims.refused.push_back({ packIndex, number, Refusal::OutOfRange, -1 });
				continue;
			}

			if (owned.count(number) != 0)
			{
				claims.refused.push_back({ packIndex, number, Refusal::OwnedByGame, -1 });
				continue;
			}

			const auto holder = holders.find(number);

			if (holder != holders.end())
			{
				claims.refused.push_back({ packIndex, number, Refusal::TakenHigher, holder->second });
				continue;
			}

			holders[number] = packIndex;
			claims.claimed.push_back({ packIndex, character });
		}
	}

	return claims;
}
