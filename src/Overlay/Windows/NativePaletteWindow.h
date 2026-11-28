#pragma once

#include "Overlay/Framework/IWindow.h"
#include "Overlay/Panels/ColorCustomizePanel.h"

#include <string>

class NativePaletteWindow : public IWindow
{
public:
	NativePaletteWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags = 0);

protected:
	void BeforeDraw() override;
	void Draw() override;
	void OnClosed() override;

private:
	ColorCustomizePanel m_panel;
};
