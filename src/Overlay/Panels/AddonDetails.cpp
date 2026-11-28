#include "Overlay/Panels/AddonDetails.h"

#include "Addons/AddonSettings.h"
#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Core/ShellOpen.h"
#include "Core/Text/Language.h"
#include "Core/Text/TextList.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr float kControlWidth = 220.0f;
constexpr const char* kMissingSentinel = "\x01__UNI2_UNSET__\x01";
const char* const kWebSchemes[] = { "https://", "http://" };

bool HasWebLink(const std::string& url)
{
	for (const char* scheme : kWebSchemes)
	{
		const size_t length = strlen(scheme);

		if (url.size() > length && _strnicmp(url.c_str(), scheme, length) == 0)
			return true;
	}

	return false;
}

void CopyToBuffer(const std::string& text, char* out, size_t outSize)
{
	if (outSize == 0)
		return;

	const size_t count = (std::min)(text.size(), outSize - 1);
	memcpy(out, text.data(), count);
	out[count] = '\0';
}

}

void AddonDetails::Draw(const AddonManager::Record& record)
{
	Sync(record);
	DrawHeader(record);
	DrawSettings(record);
}

void AddonDetails::Release()
{
	m_addonId.clear();
	std::vector<FieldState>().swap(m_fields);
}

void AddonDetails::Sync(const AddonManager::Record& record)
{
	if (TextList::SameNoCase(m_addonId, record.manifest.id) && m_fields.size() == record.manifest.settings.size())
		return;

	m_addonId = record.manifest.id;
	m_fields.clear();
	m_fields.resize(record.manifest.settings.size());

	const std::string section = AddonSettings::SectionName(record.manifest.id);
	const std::string iniPath = Settings::GetIniPath();
	char buffer[2048] = {};

	for (size_t i = 0; i < record.manifest.settings.size(); ++i)
	{
		const AddonSetting& setting = record.manifest.settings[i];
		FieldState& field = m_fields[i];

		Ini::GetString(section.c_str(), setting.key.c_str(), kMissingSentinel, buffer, sizeof(buffer), iniPath.c_str());
		const bool hasStored = strcmp(buffer, kMissingSentinel) != 0;
		const std::string raw = hasStored ? std::string(buffer) : std::string();

		switch (setting.type)
		{
		case AddonSetting::Type::Toggle:
			field.boolValue = AddonSettings::ResolveToggle(setting, raw, hasStored);
			break;
		case AddonSetting::Type::Choice:
			field.textValue = AddonSettings::ResolveChoice(setting, raw, hasStored);
			break;
		case AddonSetting::Type::Int:
			field.intValue = AddonSettings::ResolveInt(setting, raw, hasStored);
			break;
		case AddonSetting::Type::Float:
			field.floatValue = AddonSettings::ResolveFloat(setting, raw, hasStored);
			break;
		case AddonSetting::Type::Text:
			field.textValue = AddonSettings::ResolveText(setting, raw, hasStored);
			CopyToBuffer(field.textValue, field.textBuffer, sizeof(field.textBuffer));
			break;
		}
	}
}

void AddonDetails::DrawHeader(const AddonManager::Record& record)
{
	const AddonManifest& manifest = record.manifest;

	ImGui::TextUnformatted(manifest.name.c_str());

	if (!manifest.version.empty())
	{
		ImGui::SameLine();
		ImGui::TextDisabled("%s", manifest.version.c_str());
	}

	if (!manifest.author.empty())
		UiText::Muted("by %s", manifest.author.c_str());

	if (!manifest.description.empty())
		ImGui::TextWrapped("%s", manifest.description.c_str());

	if (!record.error.empty())
		UiText::Warn("%s", record.error.c_str());
	else if (!record.enabled)
		UiText::Muted("Off.");
	else if (record.loaded)
		UiText::Good("Loaded.");
	else if (manifest.IsModule() || manifest.IsAssetPack())
		UiText::Good("On.");
	else
		UiText::Muted("Restart the game to apply this add-on.");

	ImGui::Spacing();

	bool enabled = record.enabled;

	if (ImGui::Checkbox(TrLabel("On##addonenable"), &enabled))
		AddonManager::SetEnabled(manifest.id, enabled);

	if (manifest.IsLua())
	{
		ImGui::SameLine();

		if (ImGui::SmallButton(TrLabel("Reload Lua")))
			AddonManager::ReloadLua();
	}

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Open its folder")))
		ShellOpen::Open(record.folder);

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", record.folder.c_str());

	if (HasWebLink(manifest.url))
	{
		ImGui::SameLine();

		if (ImGui::SmallButton(TrLabel("Open the add-on's page")))
			ShellOpen::Open(manifest.url);

		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", manifest.url.c_str());
	}
}

void AddonDetails::DrawSettings(const AddonManager::Record& record)
{
	if (record.manifest.settings.empty())
		return;

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Settings"));

	const std::string section = AddonSettings::SectionName(record.manifest.id);

	for (size_t i = 0; i < record.manifest.settings.size(); ++i)
	{
		const AddonSetting& setting = record.manifest.settings[i];
		FieldState& field = m_fields[i];

		ImGui::PushID(setting.key.c_str());

		switch (setting.type)
		{
		case AddonSetting::Type::Toggle:
			if (ImGui::Checkbox(setting.label.c_str(), &field.boolValue))
				Settings::SaveString(section.c_str(), setting.key.c_str(),
					AddonSettings::FormatToggle(field.boolValue).c_str());
			break;

		case AddonSetting::Type::Choice:
			Ui::SetItemWidth(kControlWidth);

			if (ImGui::BeginCombo(setting.label.c_str(), field.textValue.c_str()))
			{
				for (const std::string& choice : setting.choices)
				{
					const bool selected = TextList::SameNoCase(choice, field.textValue);

					if (ImGui::Selectable(choice.c_str(), selected))
					{
						field.textValue = choice;
						Settings::SaveString(section.c_str(), setting.key.c_str(), choice.c_str());
					}

					if (selected)
						ImGui::SetItemDefaultFocus();
				}

				ImGui::EndCombo();
			}
			break;

		case AddonSetting::Type::Int:
			Ui::SetItemWidth(kControlWidth);

			if (setting.hasMin && setting.hasMax)
			{
				const int low = static_cast<int>(std::ceil(setting.minValue));
				const int high = static_cast<int>(std::floor(setting.maxValue));

				if (ImGui::SliderInt(setting.label.c_str(), &field.intValue, low, high))
					Settings::SaveInt(section.c_str(), setting.key.c_str(), field.intValue);
			}
			else if (ImGui::InputInt(setting.label.c_str(), &field.intValue))
			{
				field.intValue = AddonSettings::ResolveInt(setting, AddonSettings::FormatInt(field.intValue), true);
				Settings::SaveInt(section.c_str(), setting.key.c_str(), field.intValue);
			}
			break;

		case AddonSetting::Type::Float:
			Ui::SetItemWidth(kControlWidth);

			if (setting.hasMin && setting.hasMax)
			{
				if (ImGui::SliderFloat(setting.label.c_str(), &field.floatValue, setting.minValue, setting.maxValue))
				{
					Settings::SaveString(section.c_str(), setting.key.c_str(),
						AddonSettings::FormatFloat(field.floatValue).c_str());
				}
			}
			else if (ImGui::InputFloat(setting.label.c_str(), &field.floatValue))
			{
				field.floatValue = AddonSettings::ResolveFloat(setting, AddonSettings::FormatFloat(field.floatValue), true);
				Settings::SaveString(section.c_str(), setting.key.c_str(),
					AddonSettings::FormatFloat(field.floatValue).c_str());
			}
			break;

		case AddonSetting::Type::Text:
			Ui::SetItemWidth(kControlWidth);

			if (ImGui::InputText(setting.label.c_str(), field.textBuffer, sizeof(field.textBuffer)))
			{
				field.textValue = field.textBuffer;
				Settings::SaveString(section.c_str(), setting.key.c_str(), field.textBuffer);
			}
			break;
		}

		if (!setting.description.empty() && ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", setting.description.c_str());

		ImGui::PopID();
	}
}
