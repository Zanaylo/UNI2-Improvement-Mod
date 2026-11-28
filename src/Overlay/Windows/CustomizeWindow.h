#pragma once

#include "Overlay/Framework/IWindow.h"
#include "Overlay/Panels/CustomizePanel.h"

#include <string>

class CustomizeWindow : public IWindow
{
public:
	CustomizeWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags = 0);

protected:
	void BeforeDraw() override;
	void Draw() override;
	void OnClosed() override;

private:
	CustomizePanel m_panel;
};
