#include "Addons/AddonSettings.h"

#include "Core/Text/TextList.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr const char* kByteOrderMark = "\xEF\xBB\xBF";
constexpr const char* kLineBreaks = "\r\n";
constexpr const char* kListSeparators = ",;|";
constexpr const char* kPrefix = "setting";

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
	return !outKey.empty();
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

bool ParseInt(const std::string& raw, int& outValue)
{
	const std::string trimmed = TextList::Trimmed(raw);

	if (trimmed.empty())
		return false;

	char* end = nullptr;
	const long parsed = strtol(trimmed.c_str(), &end, 10);

	if (end == trimmed.c_str() || *end != '\0')
		return false;

	outValue = static_cast<int>(parsed);
	return true;
}

bool ParseFloat(const std::string& raw, float& outValue)
{
	const std::string trimmed = TextList::Trimmed(raw);

	if (trimmed.empty())
		return false;

	char* end = nullptr;
	const float parsed = strtof(trimmed.c_str(), &end);

	if (end == trimmed.c_str() || *end != '\0' || !std::isfinite(parsed))
		return false;

	outValue = parsed;
	return true;
}

int ClampInt(const AddonSetting& setting, int value)
{
	if (setting.hasMin)
		value = (std::max)(value, static_cast<int>(std::ceil(setting.minValue)));

	if (setting.hasMax)
		value = (std::min)(value, static_cast<int>(std::floor(setting.maxValue)));

	return value;
}

float ClampFloat(const AddonSetting& setting, float value)
{
	if (setting.hasMin)
		value = (std::max)(value, setting.minValue);

	if (setting.hasMax)
		value = (std::min)(value, setting.maxValue);

	return value;
}

struct Draft
{
	std::string key;
	std::string label;
	std::string description;
	std::string note;
	std::string type;
	std::string fallback;
	std::string minText;
	std::string maxText;
	std::vector<std::string> choices;
};

bool HasKey(const std::vector<AddonSetting>& settings, const std::string& key)
{
	for (const AddonSetting& setting : settings)
	{
		if (TextList::SameNoCase(setting.key, key))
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

bool ParseType(const Draft& draft, AddonSetting::Type& outType)
{
	if (draft.type.empty())
	{
		outType = draft.choices.empty() ? AddonSetting::Type::Text : AddonSetting::Type::Choice;
		return true;
	}

	if (TextList::SameNoCase(draft.type, "toggle") || TextList::SameNoCase(draft.type, "bool"))
	{
		outType = AddonSetting::Type::Toggle;
		return true;
	}

	if (TextList::SameNoCase(draft.type, "choice"))
	{
		outType = AddonSetting::Type::Choice;
		return true;
	}

	if (TextList::SameNoCase(draft.type, "int") || TextList::SameNoCase(draft.type, "integer"))
	{
		outType = AddonSetting::Type::Int;
		return true;
	}

	if (TextList::SameNoCase(draft.type, "float") || TextList::SameNoCase(draft.type, "number"))
	{
		outType = AddonSetting::Type::Float;
		return true;
	}

	if (TextList::SameNoCase(draft.type, "text") || TextList::SameNoCase(draft.type, "string"))
	{
		outType = AddonSetting::Type::Text;
		return true;
	}

	return false;
}

void Finalize(const Draft& draft, std::vector<AddonSetting>& out)
{
	if (draft.key.empty() || HasKey(out, draft.key))
		return;

	AddonSetting setting;
	setting.key = draft.key;
	setting.label = draft.label.empty() ? draft.key : draft.label;
	setting.description = draft.description.empty() ? draft.note : draft.description;

	if (!ParseType(draft, setting.type))
		return;

	setting.hasMin = ParseFloat(draft.minText, setting.minValue);
	setting.hasMax = ParseFloat(draft.maxText, setting.maxValue);

	if (setting.hasMin && setting.hasMax && setting.minValue > setting.maxValue)
		std::swap(setting.minValue, setting.maxValue);

	switch (setting.type)
	{
	case AddonSetting::Type::Toggle:
	{
		bool value = false;
		setting.defaultBool = ParseBool(draft.fallback, value) && value;
		setting.defaultText = AddonSettings::FormatToggle(setting.defaultBool);
		break;
	}
	case AddonSetting::Type::Choice:
	{
		for (const std::string& choice : draft.choices)
		{
			if (!HasChoice(setting.choices, choice))
				setting.choices.push_back(choice);
		}

		if (setting.choices.empty())
			return;

		setting.defaultText = setting.choices.front();

		for (const std::string& choice : setting.choices)
		{
			if (TextList::SameNoCase(choice, draft.fallback))
			{
				setting.defaultText = choice;
				break;
			}
		}

		break;
	}
	case AddonSetting::Type::Int:
	{
		int value = 0;
		ParseInt(draft.fallback, value);
		setting.defaultInt = ClampInt(setting, value);
		setting.defaultText = AddonSettings::FormatInt(setting.defaultInt);
		break;
	}
	case AddonSetting::Type::Float:
	{
		float value = 0.0f;
		ParseFloat(draft.fallback, value);
		setting.defaultFloat = ClampFloat(setting, value);
		setting.defaultText = AddonSettings::FormatFloat(setting.defaultFloat);
		break;
	}
	case AddonSetting::Type::Text:
		setting.defaultText = draft.fallback;
		break;
	}

	out.push_back(std::move(setting));
}

}

std::vector<AddonSetting> AddonSettings::Parse(const std::string& text)
{
	std::vector<AddonSetting> settings;
	Draft current;
	bool active = false;

	for (const std::string& line : TextList::Split(WithoutByteOrderMark(text), kLineBreaks))
	{
		if (IsComment(line))
			continue;

		if (IsSection(line))
		{
			if (active)
				Finalize(current, settings);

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
		else if (TextList::SameNoCase(key, "min"))
			current.minText = value;
		else if (TextList::SameNoCase(key, "max"))
			current.maxText = value;
		else if (TextList::SameNoCase(key, "description"))
			current.description = value;
		else if (TextList::SameNoCase(key, "note"))
			current.note = value;
	}

	if (active)
		Finalize(current, settings);

	return settings;
}

const AddonSetting* AddonSettings::Find(const std::vector<AddonSetting>& settings, const std::string& key)
{
	for (const AddonSetting& setting : settings)
	{
		if (TextList::SameNoCase(setting.key, key))
			return &setting;
	}

	return nullptr;
}

std::string AddonSettings::SectionName(const std::string& addonId)
{
	return "Addon." + addonId;
}

bool AddonSettings::ResolveToggle(const AddonSetting& setting, const std::string& raw, bool hasStored)
{
	if (!hasStored)
		return setting.defaultBool;

	bool value = false;
	return ParseBool(raw, value) ? value : setting.defaultBool;
}

std::string AddonSettings::ResolveChoice(const AddonSetting& setting, const std::string& raw, bool hasStored)
{
	if (!hasStored)
		return setting.defaultText;

	const std::string trimmed = TextList::Trimmed(raw);

	for (const std::string& choice : setting.choices)
	{
		if (TextList::SameNoCase(choice, trimmed))
			return choice;
	}

	return setting.defaultText;
}

int AddonSettings::ResolveInt(const AddonSetting& setting, const std::string& raw, bool hasStored)
{
	if (!hasStored)
		return setting.defaultInt;

	int value = 0;

	if (!ParseInt(raw, value))
		return setting.defaultInt;

	return ClampInt(setting, value);
}

float AddonSettings::ResolveFloat(const AddonSetting& setting, const std::string& raw, bool hasStored)
{
	if (!hasStored)
		return setting.defaultFloat;

	float value = 0.0f;

	if (!ParseFloat(raw, value))
		return setting.defaultFloat;

	return ClampFloat(setting, value);
}

std::string AddonSettings::ResolveText(const AddonSetting& setting, const std::string& raw, bool hasStored)
{
	return hasStored ? raw : setting.defaultText;
}

std::string AddonSettings::FormatToggle(bool value)
{
	return value ? "1" : "0";
}

std::string AddonSettings::FormatInt(int value)
{
	return std::to_string(value);
}

std::string AddonSettings::FormatFloat(float value)
{
	char buffer[64] = {};
	snprintf(buffer, sizeof(buffer), "%.6f", value);
	std::string text(buffer);

	const size_t dot = text.find('.');

	if (dot == std::string::npos)
		return text;

	while (!text.empty() && text.back() == '0')
		text.pop_back();

	if (!text.empty() && text.back() == '.')
		text.pop_back();

	return text == "-0" ? "0" : text;
}
