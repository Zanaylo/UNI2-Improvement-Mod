#pragma once

#include "Overlay/Framework/IWindow.h"
#include "Overlay/Panels/PlayerCardPanel.h"

#include <string>

class PlayerCardWindow : public IWindow
{
public:
	PlayerCardWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags = 0);

protected:
	void BeforeDraw() override;
	void Draw() override;
	void OnClosed() override;

private:
	PlayerCardPanel m_panel;
};
