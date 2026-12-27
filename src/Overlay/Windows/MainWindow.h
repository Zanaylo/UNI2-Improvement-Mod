#pragma once

#include "Overlay/Framework/IWindow.h"
#include "Overlay/Panels/SoundEffectsImport.h"

struct IDirect3DTexture9;

class MainWindow : public IWindow
{
public:
	MainWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags = 0);
	~MainWindow() override;

protected:
	void Draw() override;
	bool GrowsToFitContent() const override { return true; }
	void BeforeDraw() override;
	void OnClosed() override;

private:
	void EnsureLogo();
	void ReleaseLogo();
	void DrawPlayerCount();
	void DrawSteamFolderWarning();
	void DrawGameBuildWarning();
	void DrawTabs();

	void DrawTrainingTab();
	void DrawVisualsTab();
	void DrawAudioTab();
	void DrawOnlineTab();
	void DrawModTab();
	void DrawDebugTab();
	void DrawLogSection();
	void DrawDebugViewSection();
	void DrawRmlSection();
	void DrawConfigTab();

	void DrawMusicSection();
	void DrawSoundSection();
	void DrawSubtitlesSection();
	void DrawOnlineSection();
	void DrawReplaysSection();
	void DrawPerformanceSection();
	void DrawPatchSection();
	void DrawUni1LookSection();
	void DrawThemeSection();
	void DrawStagesSection();
	void DrawModsSection();
	void DrawPalettesSection();
	void DrawMiscSection();

	SoundEffectsImport m_soundEffectsImport;
	IDirect3DTexture9* m_logo = nullptr;
	bool m_logoTried = false;
};
