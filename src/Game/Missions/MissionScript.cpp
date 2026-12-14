#include "Game/Missions/MissionScript.h"

namespace {

constexpr const char* kListCall = "GetMissionListTable()";
constexpr const char* kComboCategory = "Def_TCNum_Level3_2";

constexpr const char* kOverrideKeys[] = {
	"startpos",
	"startdistance",
	"grdtype",
	"exstype",
	"hptype",
};

std::string Escaped(const std::string& text)
{
	std::string out;
	out.reserve(text.size() + 8);

	for (const char letter : text)
	{
		switch (letter)
		{
		case '\\':
			out += "\\\\";
			break;
		case '"':
			out += "\\\"";
			break;
		case '\n':
			out += "\\\\n";
			break;
		case '\r':
		case '\t':
			break;
		default:
			out += letter;
			break;
		}
	}

	return out;
}

std::string Quoted(const std::string& text)
{
	return "\"" + Escaped(text) + "\"";
}

std::string Option(const char* key, const std::string& value)
{
	if (value.empty())
		return std::string();

	return std::string(" ") + key + "=" + Quoted(value) + ",";
}

std::string Recipe(const std::vector<std::string>& steps)
{
	std::string out = "[";

	for (size_t i = 0; i < steps.size(); ++i)
	{
		if (i > 0)
			out += ",";

		out += Quoted(steps[i]);
	}

	return out + "]";
}

std::string EntryText(const MissionScript::Entry& entry, const std::string& newline)
{
	return "{\ttmp.append( { title=" + Quoted(entry.title) + ", cat=" + kComboCategory
		+ ", stringID=" + Quoted(entry.stringId) + ", expl=" + Quoted(entry.explanation)
		+ ", saveslot=" + std::to_string(entry.slot) + "," + Option("pos", entry.position)
		+ Option("enemy", entry.dummy) + Option("gauge", entry.gauge)
		+ " skill={ recipe=" + Recipe(entry.recipe) + " } } );" + newline + "}" + newline;
}

std::string CategoryOf(int menu)
{
	return std::to_string(MissionScript::kFirstCategory + menu);
}

std::string Categories(const std::vector<MissionScript::Entry>& entries)
{
	std::string out = "[";

	for (size_t i = 0; i < entries.size(); ++i)
	{
		if (i > 0)
			out += ",";

		out += CategoryOf(entries[i].menu);
	}

	return out + "]";
}

std::string Overrides(const std::vector<MissionScript::Entry>& entries, const std::string& newline)
{
	std::string out;

	for (size_t i = 0; i < entries.size(); ++i)
	{
		for (const auto& item : entries[i].overrides)
		{
			if (!MissionScript::IsAllowedOverride(item.first))
				continue;

			const std::string index = "imNativeCount + " + std::to_string(i);
			out += "if (" + index + " < Table.listcount) Table.list[" + index + "]." + item.first + " = " +
				std::to_string(item.second) + ";" + newline;
		}
	}

	return out;
}

std::string MenuText(const std::vector<MissionScript::Menu>& menus, const std::string& newline)
{
	std::string out;

	for (size_t i = 0; i < menus.size(); ++i)
	{
		out += "Table.menu.append( { title=" + Quoted(menus[i].title) + ", category="
			+ CategoryOf(static_cast<int>(i)) + ", explanation=" + Quoted(menus[i].explanation) + " } );" + newline
			+ "Table.menucount++;" + newline;
	}

	return out;
}

std::string Trailer(const std::vector<MissionScript::Entry>& entries, const std::vector<MissionScript::Menu>& menus,
	const std::string& newline)
{
	return newline
		+ "local imCategories = " + Categories(entries) + ";" + newline
		+ "for( local i = imNativeCount; i < Table.listcount; i++ )" + newline
		+ "{" + newline
		+ "\tTable.list[i].category = imCategories[i - imNativeCount];" + newline
		+ "}" + newline
		+ Overrides(entries, newline)
		+ MenuText(menus, newline);
}

size_t LineStart(const std::string& text, size_t at)
{
	const size_t previous = text.rfind('\n', at);
	return previous == std::string::npos ? 0 : previous + 1;
}

}

const char* const* MissionScript::OverrideKeys(size_t& outCount)
{
	outCount = sizeof(kOverrideKeys) / sizeof(kOverrideKeys[0]);
	return kOverrideKeys;
}

bool MissionScript::IsAllowedOverride(const std::string& key)
{
	for (const char* allowed : kOverrideKeys)
	{
		if (key == allowed)
			return true;
	}

	return false;
}

bool MissionScript::Compose(const std::string& base, const std::vector<Entry>& entries, const std::vector<Menu>& menus,
	std::string& out)
{
	const size_t call = base.find(kListCall);

	if (call == std::string::npos)
		return false;

	const std::string newline = base.find("\r\n") != std::string::npos ? "\r\n" : "\n";
	const size_t insertAt = LineStart(base, call);

	std::string added = "local imNativeCount = tmp.len();" + newline;

	for (const Entry& entry : entries)
		added += EntryText(entry, newline);

	std::string composed = base.substr(0, insertAt) + added + base.substr(insertAt);

	if (!composed.empty() && composed.back() != '\n')
		composed += newline;

	out = composed + Trailer(entries, menus, newline);
	return true;
}
