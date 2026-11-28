#pragma once

#include "Overlay/Framework/IWindow.h"
#include "Overlay/Panels/StagesPanel.h"

#include <string>

class StagesWindow : public IWindow
{
public:
	StagesWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags = 0);

protected:
	void BeforeDraw() override;
	void Draw() override;
	void OnClosed() override;

private:
	StagesPanel m_panel;
};
