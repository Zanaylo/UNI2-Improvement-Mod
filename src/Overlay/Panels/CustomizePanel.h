#pragma once

#include "Overlay/Panels/PalettesPanel.h"

class CustomizePanel
{
public:
	void Draw();
	void OnClosed();

private:
	void DrawList(float height);

	PalettesPanel::Section m_section = PalettesPanel::Section_Palette;
};
