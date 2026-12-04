#include "Overlay/Widgets/PaletteCreditField.h"

#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Core/Text/Language.h"
#include "Network/PaletteHub/PaletteHubCredit.h"
#include "Network/PaletteHub/PaletteHubSession.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

#include <cstring>

namespace {

constexpr float kFieldWidth = 220.0f;

std::vector<std::string> OwnNames()
{
	char creator[PaletteFile::kCreatorLength] = {};
	Ini::GetString("Palette", "Creator", "", creator, sizeof(creator), Settings::GetIniPath().c_str());

	return { creator, PaletteHubSession::Current().name };
}

}

void PaletteCreditField::Prefill(const std::vector<std::string>& fileAuthors)
{
	const std::vector<std::string> suggestions = PaletteHubCredit::Suggest(fileAuthors, OwnNames());

	m_typedForAll = PaletteHubCredit::Agree(suggestions);
	strncpy_s(m_text, m_typedForAll && !suggestions.empty() ? suggestions.front().c_str() : "", _TRUNCATE);
}

void PaletteCreditField::Clear()
{
	m_text[0] = '\0';
	m_typedForAll = false;
}

void PaletteCreditField::Draw()
{
	ImGui::TextUnformatted(Tr("Credits (original author)"));
	Ui::SetItemWidth(kFieldWidth);
	ImGui::InputText("##credit", m_text, sizeof(m_text));

	UiText::Muted("%s", m_typedForAll
		? Tr("Leave it empty if you made the palette.")
		: Tr("Leave it empty to use the Author saved in each palette."));
}

std::vector<std::string> PaletteCreditField::Resolve(const std::vector<std::string>& fileAuthors) const
{
	return PaletteHubCredit::Resolve(m_text, PaletteHubCredit::Suggest(fileAuthors, OwnNames()), m_typedForAll);
}
