#include "Game/Files/ModOptions.h"

#include "Core/Text/TextList.h"

#include <cctype>
#include <cstring>

namespace {

constexpr const char* kByteOrderMark = "\xEF\xBB\xBF";
constexpr const char* kLineBreaks = "\r\n";
constexpr const char* kListSeparators = ",;|";
constexpr const char* kPrefix = "option";

bool IsComment(const std::string& line)
{
	return line.empty() || line[0] == ';' || line[0] == '#';
}

bool IsSection(const std::string& line)
{
	return line.size() >= 2 && line.front() == '[' && line.back() == ']';
}

std::string WithoutByteOrderMark(const std::string& text)
{
	return text.compare(0, 3, kByteOrderMark) == 0 ? text.substr(3) : text;
}

bool SafeSegment(const std::string& name)
{
	if (name.empty() || name == "." || name == "..")
		return false;

	for (const char ch : name)
	{
		if (ch == '\\' || ch == '/' || ch == ':')
			return false;
	}

	return name.find("..") == std::string::npos;
}

bool ParseHeader(const std::string& header, std::string& outKey)
{
	const size_t prefixLen = strlen(kPrefix);

	if (header.size() <= prefixLen)
		return false;

	if (!TextList::SameNoCase(header.substr(0, prefixLen), kPrefix))
		return false;

	if (!isspace(static_cast<unsigned char>(header[prefixLen])))
		return false;

	outKey = TextList::Trimmed(header.substr(prefixLen + 1));
	return SafeSegment(outKey);
}

bool ParseBool(const std::string& raw, bool& outValue)
{
	const std::string trimmed = TextList::Trimmed(raw);

	if (TextList::SameNoCase(trimmed, "on") || TextList::SameNoCase(trimmed, "true") ||
		TextList::SameNoCase(trimmed, "yes") || trimmed == "1")
	{
		outValue = true;
		return true;
	}

	if (TextList::SameNoCase(trimmed, "off") || TextList::SameNoCase(trimmed, "false") ||
		TextList::SameNoCase(trimmed, "no") || trimmed == "0")
	{
		outValue = false;
		return true;
	}

	return false;
}

struct Draft
{
	std::string key;
	std::string label;
	std::string description;
	std::string note;
	std::string type;
	std::string fallback;
	std::vector<std::string> choices;
};

bool HasKey(const std::vector<ModOption>& options, const std::string& key)
{
	for (const ModOption& option : options)
	{
		if (TextList::SameNoCase(option.key, key))
			return true;
	}

	return false;
}

bool HasChoice(const std::vector<std::string>& choices, const std::string& value)
{
	for (const std::string& choice : choices)
	{
		if (TextList::SameNoCase(choice, value))
			return true;
	}

	return false;
}

void Finalize(const Draft& draft, std::vector<ModOption>& out)
{
	if (draft.key.empty() || HasKey(out, draft.key))
		return;

	ModOption option;
	option.key = draft.key;
	option.label = draft.label.empty() ? draft.key : draft.label;
	option.description = draft.description.empty() ? draft.note : draft.description;

	if (TextList::SameNoCase(draft.type, "toggle") || TextList::SameNoCase(draft.type, "bool"))
	{
		option.kind = ModOption::Kind::Toggle;
		bool on = false;
		option.fallback = (ParseBool(draft.fallback, on) && on) ? ModOptions::kOn : ModOptions::kOff;
		out.push_back(std::move(option));
		return;
	}

	if (!draft.type.empty() && !TextList::SameNoCase(draft.type, "choice"))
		return;

	option.kind = ModOption::Kind::Choice;

	for (const std::string& choice : draft.choices)
	{
		if (SafeSegment(choice) && !HasChoice(option.choices, choice))
			option.choices.push_back(choice);
	}

	if (option.choices.empty())
		return;

	option.fallback = option.choices.front();

	for (const std::string& choice : option.choices)
	{
		if (TextList::SameNoCase(choice, draft.fallback))
		{
			option.fallback = choice;
			break;
		}
	}

	out.push_back(std::move(option));
}

std::string LookupChoice(const std::map<std::string, std::string>& chosen, const std::string& key)
{
	const auto direct = chosen.find(key);

	if (direct != chosen.end())
		return direct->second;

	for (const auto& entry : chosen)
	{
		if (TextList::SameNoCase(entry.first, key))
			return entry.second;
	}

	return std::string();
}

}

std::vector<ModOption> ModOptions::Parse(const std::string& text)
{
	std::vector<ModOption> options;
	Draft current;
	bool active = false;

	for (const std::string& line : TextList::Split(WithoutByteOrderMark(text), kLineBreaks))
	{
		if (IsComment(line))
			continue;

		if (IsSection(line))
		{
			if (active)
				Finalize(current, options);

			current = Draft();
			const std::string header = TextList::Trimmed(line.substr(1, line.size() - 2));
			active = ParseHeader(header, current.key);
			continue;
		}

		if (!active)
			continue;

		const size_t equals = line.find('=');

		if (equals == std::string::npos)
			continue;

		const std::string key = TextList::Trimmed(line.substr(0, equals));
		const std::string value = TextList::Trimmed(line.substr(equals + 1));

		if (TextList::SameNoCase(key, "label"))
			current.label = value;
		else if (TextList::SameNoCase(key, "type"))
			current.type = value;
		else if (TextList::SameNoCase(key, "choices"))
			current.choices = TextList::Split(value, kListSeparators);
		else if (TextList::SameNoCase(key, "default"))
			current.fallback = value;
		else if (TextList::SameNoCase(key, "description"))
			current.description = value;
		else if (TextList::SameNoCase(key, "note"))
			current.note = value;
	}

	if (active)
		Finalize(current, options);

	return options;
}

std::string ModOptions::Resolve(const ModOption& option, const std::string& raw)
{
	if (option.kind == ModOption::Kind::Toggle)
	{
		bool on = false;

		if (ParseBool(raw, on))
			return on ? kOn : kOff;

		return option.fallback == kOn ? kOn : kOff;
	}

	const std::string trimmed = TextList::Trimmed(raw);

	for (const std::string& choice : option.choices)
	{
		if (TextList::SameNoCase(choice, trimmed))
			return choice;
	}

	return option.fallback;
}

bool ModOptions::IsOn(const ModOption& option, const std::string& raw)
{
	return Resolve(option, raw) == kOn;
}

std::vector<std::string> ModOptions::ActiveFolders(const std::vector<ModOption>& options,
	const std::map<std::string, std::string>& chosen)
{
	std::vector<std::string> folders;

	for (const ModOption& option : options)
	{
		const std::string picked = Resolve(option, LookupChoice(chosen, option.key));

		if (option.kind == ModOption::Kind::Toggle)
		{
			if (picked == kOn)
				folders.push_back(std::string(kFolder) + "\\" + option.key + "\\" + kOn);

			continue;
		}

		if (!picked.empty())
			folders.push_back(std::string(kFolder) + "\\" + option.key + "\\" + picked);
	}

	return folders;
}
