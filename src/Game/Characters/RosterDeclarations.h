#pragma once

#include <optional>
#include <string>
#include <vector>

namespace RosterDeclarations
{
	struct Character
	{
		int number = -1;
		std::string name;
		int stage = 1;
		int music = 1;
		std::optional<int> order;
		std::optional<int> drawType;
		std::optional<int> row;
		std::optional<int> iconX;
		std::optional<int> iconY;
		std::string icon;
		std::string hiddenIcon;
	};

	enum class Refusal
	{
		OutOfRange,
		OwnedByGame,
		TakenHigher,
	};

	struct Claimed
	{
		int pack;
		Character character;
	};

	struct Refused
	{
		int pack;
		int number;
		Refusal why;
		int holder;
	};

	struct Claims
	{
		std::vector<Claimed> claimed;
		std::vector<Refused> refused;
	};

	std::vector<Character> Parse(const std::string& modIni);

	Claims Claim(const std::vector<std::vector<Character>>& packsTopDown, const std::vector<int>& gameNumbers);
}
