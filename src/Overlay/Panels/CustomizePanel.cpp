#include "Overlay/Panels/CustomizePanel.h"

#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/UiScale.h"

#include <imgui.h>

namespace {

struct SectionRow
{
	PalettesPanel::Section section;
	const char* label;
	const char* detail;
};

const SectionRow kRows[] = {
	{ PalettesPanel::Section_Palette, TrKey("Palette"),
		TrKey("The palette each player wears, the editor and the library.") },
	{ PalettesPanel::Section_Native, TrKey("Native Palette"),
		TrKey("The game's own colour slots from Customize.") },
	{ PalettesPanel::Section_PlayerCard, TrKey("Player Card"),
		TrKey("Your title, plate and card layers.") },
	{ PalettesPanel::Section_Legacy, TrKey("Palette (legacy)"),
		TrKey("The old palette list, kept for older files.") },
};

constexpr float kListWidth = 280.0f;
constexpr float kRowLines = 2.6f;

}

void CustomizePanel::Draw()
{
	if (!PalettesPanel::Shows(m_section))
		m_section = PalettesPanel::Section_Palette;

	const float height = ImGui::GetContentRegionAvail().y;

	DrawList(height);
	ImGui::SameLine();

	if (ImGui::BeginChild("##customcontent", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
		PalettesPanel::DrawSection(m_section);

	ImGui::EndChild();
}

void CustomizePanel::OnClosed()
{
	PalettesPanel::Release();
}

void CustomizePanel::DrawList(float height)
{
	if (ImGui::BeginChild("##customlist", ImVec2(Ui::Scaled(kListWidth), height), ImGuiChildFlags_Borders))
	{
		const float rowHeight = ImGui::GetTextLineHeightWithSpacing() * kRowLines;

		for (const SectionRow& row : kRows)
		{
			if (!PalettesPanel::Shows(row.section))
				continue;

			ImGui::PushID(row.section);

			if (ListRow::Begin(m_section == row.section, rowHeight))
				m_section = row.section;

			ListRow::Texts(Tr(row.label), Tr(row.detail), Ui::Scaled(kListWidth));
			ImGui::PopID();
		}
	}

	ImGui::EndChild();
}
