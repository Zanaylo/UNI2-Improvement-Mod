#pragma once

#include <string>
#include <vector>

struct AddonSetting
{
	enum class Type
	{
		Toggle,
		Choice,
		Int,
		Float,
		Text,
	};

	std::string key;
	std::string label;
	std::string description;
	Type type = Type::Text;
	std::vector<std::string> choices;
	std::string defaultText;
	bool defaultBool = false;
	int defaultInt = 0;
	float defaultFloat = 0.0f;
	bool hasMin = false;
	bool hasMax = false;
	float minValue = 0.0f;
	float maxValue = 0.0f;
};

namespace AddonSettings
{
	std::vector<AddonSetting> Parse(const std::string& text);
	const AddonSetting* Find(const std::vector<AddonSetting>& settings, const std::string& key);

	std::string SectionName(const std::string& addonId);

	bool ResolveToggle(const AddonSetting& setting, const std::string& raw, bool hasStored);
	std::string ResolveChoice(const AddonSetting& setting, const std::string& raw, bool hasStored);
	int ResolveInt(const AddonSetting& setting, const std::string& raw, bool hasStored);
	float ResolveFloat(const AddonSetting& setting, const std::string& raw, bool hasStored);
	std::string ResolveText(const AddonSetting& setting, const std::string& raw, bool hasStored);

	std::string FormatToggle(bool value);
	std::string FormatInt(int value);
	std::string FormatFloat(float value);
}
