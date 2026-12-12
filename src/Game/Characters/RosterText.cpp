#include "Game/Characters/RosterText.h"

#include "Core/Config/IniDocument.h"
#include "Game/Characters/CharaSlots.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <set>

namespace {

using RosterDeclarations::Character;

constexpr const char* kTableName = "chara_no";
constexpr const char* kSelectTable = "SelectTable";
constexpr const char* kDataSection = "data";
constexpr const char* kCrLf = "\r\n";
constexpr const char* kLf = "\n";

// CSelAnim.ini 1.43: x = -325 + 50 * column on both rows, y = 126 and 258.
constexpr int kIconHalfStep = 25;
constexpr int kFirstRowY = 126;
constexpr int kRowStep = 132;
constexpr int kDelayStep = 2;
constexpr int kIconFrames = 4;

struct Row
{
	size_t open;
	size_t close;
	std::vector<int> values;
};

struct Placement
{
	int x;
	int y;
};

bool IsWordLetter(char letter)
{
	return isalnum(static_cast<unsigned char>(letter)) != 0 || letter == '_';
}

std::string CodeOnly(const std::string& text)
{
	enum class State { Code, LineComment, BlockComment, String };

	std::string code = text;
	State state = State::Code;
	char quote = 0;

	for (size_t at = 0; at < code.size(); ++at)
	{
		const char letter = text[at];
		const char next = at + 1 < text.size() ? text[at + 1] : 0;

		switch (state)
		{
		case State::Code:
			if (letter == '/' && (next == '/' || next == '*'))
			{
				state = next == '/' ? State::LineComment : State::BlockComment;
				code[at] = ' ';
				code[++at] = ' ';
			}
			else if (letter == '"' || letter == '\'')
			{
				state = State::String;
				quote = letter;
			}
			break;

		case State::LineComment:
			if (letter == '\n')
				state = State::Code;
			else
				code[at] = ' ';
			break;

		case State::BlockComment:
			code[at] = letter == '\n' ? '\n' : ' ';

			if (letter == '*' && next == '/')
			{
				code[++at] = ' ';
				state = State::Code;
			}
			break;

		case State::String:
			if (letter == '\\' && next != 0)
			{
				code[at] = ' ';
				code[++at] = ' ';
			}
			else if (letter == quote)
			{
				state = State::Code;
			}
			else
			{
				code[at] = ' ';
			}
			break;
		}
	}

	return code;
}

size_t SkipSpace(const std::string& code, size_t at)
{
	while (at < code.size() && isspace(static_cast<unsigned char>(code[at])) != 0)
		++at;

	return at;
}

bool ReadNumber(const std::string& code, size_t& at, int& out)
{
	const size_t start = at;
	int value = 0;

	while (at < code.size() && isdigit(static_cast<unsigned char>(code[at])) != 0)
		value = value * 10 + (code[at++] - '0');

	out = value;
	return at > start;
}

bool FindWord(const std::string& code, const char* word, size_t from, size_t& out)
{
	const size_t length = strlen(word);

	for (size_t at = code.find(word, from); at != std::string::npos; at = code.find(word, at + 1))
	{
		const bool startsWord = at == 0 || !IsWordLetter(code[at - 1]);
		const bool endsWord = at + length >= code.size() || !IsWordLetter(code[at + length]);

		if (startsWord && endsWord)
		{
			out = at + length;
			return true;
		}
	}

	return false;
}

size_t MatchingClose(const std::string& code, size_t open)
{
	int depth = 0;

	for (size_t at = open; at < code.size(); ++at)
	{
		if (code[at] == '[')
			++depth;
		else if (code[at] == ']' && --depth == 0)
			return at;
	}

	return std::string::npos;
}

std::vector<int> NumbersIn(const std::string& code, size_t begin, size_t end)
{
	std::vector<int> numbers;

	for (size_t at = begin; at < end;)
	{
		int value = 0;

		if (ReadNumber(code, at, value))
			numbers.push_back(value);
		else
			++at;
	}

	return numbers;
}

std::vector<Row> FindRows(const std::string& text)
{
	const std::string code = CodeOnly(text);
	std::vector<Row> rows;
	size_t at = 0;

	if (!FindWord(code, kSelectTable, 0, at))
		return rows;

	at = SkipSpace(code, at);

	if (at >= code.size() || code[at] != '=')
		return rows;

	const size_t outer = SkipSpace(code, at + 1);

	if (outer >= code.size() || code[outer] != '[')
		return rows;

	const size_t outerClose = MatchingClose(code, outer);

	if (outerClose == std::string::npos)
		return rows;

	for (size_t open = code.find('[', outer + 1); open != std::string::npos && open < outerClose;
		open = code.find('[', open + 1))
	{
		const size_t close = MatchingClose(code, open);

		if (close == std::string::npos || close > outerClose)
			break;

		rows.push_back({ open, close, NumbersIn(code, open + 1, close) });
		open = close;
	}

	return rows;
}

const char* LineBreak(const std::string& text)
{
	return text.find(kCrLf) != std::string::npos ? kCrLf : kLf;
}

std::string WithoutCharacters(const std::string& text, const char* unwanted)
{
	std::string kept;

	for (const char letter : text)
	{
		if (strchr(unwanted, letter) == nullptr)
			kept += letter;
	}

	return kept;
}

std::string Line(const char* format, ...)
{
	char line[256] = {};
	va_list arguments;
	va_start(arguments, format);
	vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	return line;
}

std::vector<Character> ByNumber(const RosterText::Characters& characters)
{
	std::vector<Character> sorted = characters;
	std::sort(sorted.begin(), sorted.end(),
		[](const Character& left, const Character& right) { return left.number < right.number; });
	return sorted;
}

size_t IconCount(const std::vector<int>& row)
{
	return static_cast<size_t>(std::count_if(row.begin(), row.end(),
		[](int value) { return value != CharaSlots::kRandom; }));
}

size_t TargetRow(const std::vector<Row>& rows, const Character& character)
{
	if (character.row && *character.row >= 1 && static_cast<size_t>(*character.row) <= rows.size())
		return static_cast<size_t>(*character.row - 1);

	size_t target = 0;

	for (size_t row = 1; row < rows.size(); ++row)
	{
		if (IconCount(rows[row].values) < IconCount(rows[target].values))
			target = row;
	}

	return target;
}

void InsertBeforeRandom(std::vector<int>& row, int number)
{
	size_t at = row.size();

	while (at > 0 && row[at - 1] == CharaSlots::kRandom)
		--at;

	row.insert(row.begin() + static_cast<std::ptrdiff_t>(at), number);
}

void MakeRectangular(std::vector<Row>& rows)
{
	size_t widest = 0;

	for (const Row& row : rows)
		widest = std::max(widest, row.values.size());

	for (Row& row : rows)
		row.values.resize(widest, CharaSlots::kRandom);
}

std::string RowText(const std::vector<int>& values)
{
	std::string text = "[ ";

	for (size_t i = 0; i < values.size(); ++i)
		text += (i == 0 ? "" : ",") + std::to_string(values[i]);

	return text + " ]";
}

std::string TableEntry(const Character& character, const char* lineBreak)
{
	const std::string name = WithoutCharacters(character.name, "\"\\\r\n");
	const std::string folder = CharaSlots::FolderName(character.number);

	std::string entry = Line("chara_no[%d] =%s{%s", character.number, lineBreak, lineBreak);
	entry += Line("\tname_short = \"%s\",%s", folder.c_str(), lineBreak);
	entry += Line("\tname_long = \"%s\",%s", name.c_str(), lineBreak);
	entry += Line("\tname_str = \"%s\",%s", name.c_str(), lineBreak);
	entry += Line("\tname_master = \"%s\",%s", name.c_str(), lineBreak);
	entry += Line("\tisAlive = 1,%s", lineBreak);

	if (character.drawType)
		entry += Line("\tdrawtype = %d,%s", *character.drawType, lineBreak);

	entry += Line("\tstage = %d,%s", character.stage, lineBreak);
	entry += Line("\tbgm = %d,%s", character.music, lineBreak);
	entry += Line("\torder = %d,%s", character.order.value_or(character.number), lineBreak);
	entry += Line("};%s", lineBreak);

	return entry;
}

std::string SectionName(int number)
{
	return Line("%03d", number);
}

int LastDelay(const IniDocument& icons)
{
	int last = 0;

	for (const std::string& section : icons.SectionNames())
		last = std::max(last, icons.Int(section, "delay", 0));

	return last;
}

int RowHeight(const IniDocument& icons, const std::vector<int>& row, size_t rowIndex)
{
	for (const int number : row)
	{
		const int y = icons.Int(SectionName(number), "position_y", INT_MIN);

		if (y != INT_MIN)
			return y;
	}

	return kFirstRowY + static_cast<int>(rowIndex) * kRowStep;
}

std::map<int, Placement> Recentre(IniDocument& icons, const std::vector<std::vector<int>>& rows,
	const std::set<int>& added)
{
	std::map<int, Placement> placements;

	for (size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex)
	{
		const std::vector<int>& row = rows[rowIndex];

		if (std::none_of(row.begin(), row.end(), [&added](int number) { return added.count(number) != 0; }))
			continue;

		std::vector<int> iconsInRow;
		std::copy_if(row.begin(), row.end(), std::back_inserter(iconsInRow),
			[](int number) { return number != CharaSlots::kRandom; });

		const int count = static_cast<int>(iconsInRow.size());
		const int y = RowHeight(icons, iconsInRow, rowIndex);

		for (int column = 0; column < count; ++column)
		{
			const int number = iconsInRow[static_cast<size_t>(column)];
			const int x = (2 * column - (count - 1)) * kIconHalfStep;
			placements[number] = { x, y };

			std::string unused;

			if (added.count(number) == 0 && icons.Find(SectionName(number), "position_x", unused))
				icons.Set(SectionName(number), "position_x", " " + std::to_string(x));
		}
	}

	return placements;
}

std::string IconSection(const Character& character, Placement placement, int delay, const char* lineBreak)
{
	const std::string icon = character.icon.empty()
		? "icon_" + CharaSlots::FolderName(character.number)
		: character.icon;

	std::string section = Line("[%03d]%s", character.number, lineBreak);
	section += Line("icon = %s%s", icon.c_str(), lineBreak);

	if (!character.hiddenIcon.empty())
		section += Line("hiddun_icon = %s%s", character.hiddenIcon.c_str(), lineBreak);

	section += Line("position_x = %d%s", character.iconX.value_or(placement.x), lineBreak);
	section += Line("position_y = %d%s", character.iconY.value_or(placement.y), lineBreak);
	section += Line("delay = %d%s", delay, lineBreak);
	section += Line("on_1p = cursor_0_1p%s", lineBreak);
	section += Line("on_2p = cursor_0_2p%s", lineBreak);
	section += Line("on_1p_2p = cursor_0_3p%s", lineBreak);
	section += Line("icon_animation_allpattern = %d;%s", kIconFrames, lineBreak);

	return section;
}

bool HasSection(const IniDocument& icons, const std::string& wanted)
{
	const std::vector<std::string> sections = icons.SectionNames();

	return std::any_of(sections.begin(), sections.end(),
		[&wanted](const std::string& section) { return _stricmp(section.c_str(), wanted.c_str()) == 0; });
}

std::string EndedWith(const std::string& text, const char* lineBreak)
{
	if (text.empty() || text.back() == '\n')
		return text;

	return text + lineBreak;
}

}

std::vector<int> RosterText::DefinedNumbers(const std::string& charaTable)
{
	const std::string code = CodeOnly(charaTable);
	std::set<int> defined;

	for (size_t at = 0; FindWord(code, kTableName, at, at);)
	{
		size_t cursor = SkipSpace(code, at);

		if (cursor >= code.size() || code[cursor] != '[')
			continue;

		cursor = SkipSpace(code, cursor + 1);
		int number = 0;

		if (!ReadNumber(code, cursor, number))
			continue;

		cursor = SkipSpace(code, cursor);

		if (cursor >= code.size() || code[cursor] != ']')
			continue;

		cursor = SkipSpace(code, cursor + 1);

		const bool assigned = cursor < code.size() && code[cursor] == '=' &&
			(cursor + 1 >= code.size() || code[cursor + 1] != '=');

		if (assigned)
			defined.insert(number);
	}

	return std::vector<int>(defined.begin(), defined.end());
}

std::vector<std::vector<int>> RosterText::SelectRows(const std::string& charaTable)
{
	std::vector<std::vector<int>> rows;

	for (const Row& row : FindRows(charaTable))
		rows.push_back(row.values);

	return rows;
}

std::string RosterText::ComposeCharaTable(const std::string& base, const Characters& added)
{
	if (added.empty())
		return base;

	const char* const lineBreak = LineBreak(base);
	const std::vector<Character> sorted = ByNumber(added);
	std::vector<Row> rows = FindRows(base);

	for (const Character& character : sorted)
	{
		if (!rows.empty())
			InsertBeforeRandom(rows[TargetRow(rows, character)].values, character.number);
	}

	MakeRectangular(rows);

	std::string composed = base;

	for (size_t i = rows.size(); i-- > 0;)
		composed.replace(rows[i].open, rows[i].close - rows[i].open + 1, RowText(rows[i].values));

	composed = EndedWith(composed, lineBreak);

	for (const Character& character : sorted)
		composed += lineBreak + TableEntry(character, lineBreak);

	return composed;
}

std::string RosterText::ComposeSelectIcons(const std::string& base, const std::string& composedCharaTable,
	const Characters& added)
{
	if (added.empty())
		return base;

	const char* const lineBreak = LineBreak(base);
	IniDocument icons = IniDocument::Parse(base);

	std::set<int> numbers;

	for (const Character& character : added)
		numbers.insert(character.number);

	const std::map<int, Placement> placements = Recentre(icons, SelectRows(composedCharaTable), numbers);
	int delay = LastDelay(icons);
	std::string composed = EndedWith(icons.Text(), lineBreak);

	for (const Character& character : ByNumber(added))
	{
		if (HasSection(icons, SectionName(character.number)))
			continue;

		const auto placed = placements.find(character.number);
		const Placement placement = placed != placements.end() ? placed->second : Placement{ 0, kFirstRowY };

		delay += kDelayStep;
		composed += lineBreak + IconSection(character, placement, delay, lineBreak);
	}

	return composed;
}

std::string RosterText::ComposeNames(const std::string& base, const Characters& added)
{
	if (added.empty())
		return base;

	IniDocument names = IniDocument::Parse(base);

	for (const Character& character : ByNumber(added))
	{
		const std::string key = SectionName(character.number);
		std::string unused;

		if (!names.Find(kDataSection, key, unused))
			names.Set(kDataSection, key + " ", " " + WithoutCharacters(character.name, "\r\n"));
	}

	return names.Text();
}
