#include "Overlay/Framework/WindowContainer.h"

#include "Core/Boot/Standby.h"
#include "Core/info.h"
#include "Core/Config/interfaces.h"
#include "Core/Text/TrKey.h"
#include "Overlay/Windows/DebugWindow.h"
#include "Overlay/Windows/NativePaletteWindow.h"
#include "Overlay/Windows/PlayerCardWindow.h"
#include "Overlay/Windows/DummyScriptGuideWindow.h"
#include "Overlay/Windows/FrameMeterLegendWindow.h"
#include "Overlay/Windows/HitboxLegendWindow.h"
#include "Overlay/Windows/LogWindow.h"
#include "Overlay/Windows/PaletteEditorWindow.h"
#include "Overlay/Windows/PaletteLibraryWindow.h"
#include "Overlay/Windows/PaletteWindow.h"
#include "Overlay/Windows/MusicWindow.h"
#include "Overlay/Windows/SoundWindow.h"
#include "Overlay/Windows/SubtitlesWindow.h"
#include "Overlay/Windows/MiscWindow.h"
#include "Overlay/Windows/ModsWindow.h"
#include "Overlay/Windows/StageFieldsWindow.h"
#include "Overlay/Windows/StagesWindow.h"
#include "Overlay/Windows/PatchWindow.h"
#include "Overlay/Windows/NetplayWindow.h"
#include "Overlay/Windows/ReplaysWindow.h"
#include "Overlay/Windows/PerformanceWindow.h"
#include "Overlay/Windows/PlayerControlWindow.h"
#include "Overlay/Windows/ThemeWindow.h"
#include "Screens/ScreenDirector.h"
#include "Overlay/Windows/UpdateNotifierWindow.h"
#include "Overlay/Windows/HitboxOverlay.h"
#include "Overlay/Windows/MainWindow.h"
#include "Overlay/Windows/StandbyWindow.h"

WindowContainer::WindowContainer()
{
	m_windows[WindowType_UpdateNotifier] = std::make_unique<UpdateNotifierWindow>("Update available", true);

	if (Standby::IsOn())
	{
		m_windows[WindowType_Main] = std::make_unique<StandbyWindow>(TrKey("Waiting for a mod update###standby"), true);
		return;
	}

	m_windows[WindowType_Main] = std::make_unique<MainWindow>(
		UNI2_IM_NAME " " UNI2_IM_VERSION UNI2_IM_BUILD_TAG, true);

	m_windows[WindowType_HitboxOverlay] = std::make_unique<HitboxOverlay>(
		"##hitboxoverlay", false,
		ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing |
		ImGuiWindowFlags_NoBackground);

	m_windows[WindowType_FrameMeterLegend] = std::make_unique<FrameMeterLegendWindow>(
		"Frame Meter", true);

	m_windows[WindowType_HitboxLegend] = std::make_unique<HitboxLegendWindow>(
		"Hitbox Types", true);

	m_windows[WindowType_DummyScriptGuide] = std::make_unique<DummyScriptGuideWindow>(
		"Dummy script", true);

	m_windows[WindowType_PlayerControl] = std::make_unique<PlayerControlWindow>(
		"Player Control", true);

	m_windows[WindowType_PaletteEditor] = std::make_unique<PaletteEditorWindow>(
		"Palette editor", true);

	m_windows[WindowType_Palette] = std::make_unique<PaletteWindow>("Palette", true);

	m_windows[WindowType_PaletteLibrary] = std::make_unique<PaletteLibraryWindow>("Palette library", true);

	m_windows[WindowType_NativePalette] = std::make_unique<NativePaletteWindow>("Native Palette", true);

	m_windows[WindowType_PlayerCard] = std::make_unique<PlayerCardWindow>("Player Card", true);

	m_windows[WindowType_Performance] = std::make_unique<PerformanceWindow>("Performance editor", true);

	m_windows[WindowType_Netplay] = std::make_unique<NetplayWindow>("Netplay", true);

	m_windows[WindowType_Replays] = std::make_unique<ReplaysWindow>("Replays", true);

	m_windows[WindowType_Music] = std::make_unique<MusicWindow>("Music", true);

	m_windows[WindowType_Sound] = std::make_unique<SoundWindow>("Voices and sound", true);

	m_windows[WindowType_Subtitles] = std::make_unique<SubtitlesWindow>("Subtitles", true);

	m_windows[WindowType_Patches] = std::make_unique<PatchWindow>("Game patches", true);

	m_windows[WindowType_Stages] = std::make_unique<StagesWindow>("Stages", true);

	m_windows[WindowType_StageFields] = std::make_unique<StageFieldsWindow>(
		"Advanced###stagefields", true);

	m_windows[WindowType_Mods] = std::make_unique<ModsWindow>("Mods", true);

	m_windows[WindowType_Misc] = std::make_unique<MiscWindow>("Character art", true);

	if (!ScreenDirector::kOnHold)
		m_windows[WindowType_Theme] = std::make_unique<ThemeWindow>("Theme", true);

	m_windows[WindowType_Debug] = std::make_unique<DebugWindow>("Debug view", true);

	m_windows[WindowType_Log] = std::make_unique<LogWindow>("Log", true);
}

void WindowContainer::UpdateAll()
{
	for (auto& entry : m_windows)
		entry.second->Update();
}

bool WindowContainer::AnyWindowOpen() const
{
	for (const auto& entry : m_windows)
	{
		if (entry.second->IsOpen())
			return true;
	}

	return false;
}

bool WindowContainer::AnyInteractiveWindowOpen() const
{
	for (const auto& entry : m_windows)
	{
		if (entry.first != WindowType_HitboxOverlay && entry.second->IsOpen())
			return true;
	}

	return false;
}

void WindowContainer::CloseInteractive()
{
	for (auto& entry : m_windows)
	{
		if (entry.first != WindowType_HitboxOverlay && entry.second->IsOpen())
			entry.second->Close();
	}
}

IWindow* WindowContainer::GetWindow(WindowType type) const
{
	const auto it = m_windows.find(type);
	if (it == m_windows.end())
		return nullptr;

	return it->second.get();
}
