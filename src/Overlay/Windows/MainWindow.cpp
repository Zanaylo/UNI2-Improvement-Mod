#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Windows/MainWindow.h"
#include "Overlay/Windows/MainTabs.h"

#include "Addons/AddonManager.h"

#include "Overlay/Panels/ConfigPanel.h"
#include "Overlay/Panels/PalettesPanel.h"
#include "Overlay/Panels/PatchOptions.h"
#include "Overlay/Panels/TrainingPanel.h"
#include "Overlay/Rml/RmlHost.h"
#include "Game/Replays/ReplayFiles.h"

#include "Core/info.h"
#include "Core/Formats/ImageDecode.h"
#include "Core/Log/LogRing.h"
#include "Core/logger.h"
#include "Core/Config/Features.h"
#include "Core/Config/interfaces.h"
#include "Core/Config/Settings.h"
#include "Core/utils.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Draw/TextureGraveyard.h"
#include "Game/Lobby/NameCensor.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Audio/BgmControl.h"
#include "Network/PlayerCount.h"
#include "Game/Audio/BgmNames.h"
#include "Screens/ScreenDirector.h"
#include "Screens/ScreenTheme.h"
#include "Overlay/Widgets/BoldText.h"
#include "Overlay/Widgets/Cards.h"
#include "Overlay/Widgets/GekkoNetInstall.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/UiText.h"
#include "Overlay/Framework/WindowManager.h"
#include "Game/Files/InstallCheck.h"
#include "Game/Files/ModPacks.h"
#include "Game/Stages/BgCeiling.h"
#include "Game/Stages/StageLibrary.h"
#include "Game/Audio/SoundPacks.h"
#include "Game/Subtitles/SubtitleWatch.h"
#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"

#include <Windows.h>
#include <d3d9.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr float kBaseWidthInFonts = 34.0f;

IWindow* WindowOf(WindowType type)
{
	WindowContainer* const container = WindowManager::GetInstance().GetContainer();
	return container != nullptr ? container->GetWindow(type) : nullptr;
}

IWindow* LauncherTitle(const char* title, WindowType type)
{
	IWindow* const window = WindowOf(type);

	if (window == nullptr)
		return nullptr;

	if (Cards::TitleWithToggle(title, window->IsOpen()))
		window->Toggle();

	return window;
}

struct ModuleWindow
{
	FeatureCatalog::Id module;
	WindowType window;
};

const ModuleWindow kModuleWindows[] = {
	{ FeatureCatalog::Id_Music, WindowType_Music },
	{ FeatureCatalog::Id_VoicesAndSound, WindowType_Sound },
	{ FeatureCatalog::Id_Subtitles, WindowType_Subtitles },
	{ FeatureCatalog::Id_GamePatches, WindowType_Patches },
	{ FeatureCatalog::Id_Palettes, WindowType_Palette },
	{ FeatureCatalog::Id_Palettes, WindowType_PaletteLibrary },
	{ FeatureCatalog::Id_Palettes, WindowType_NativePalette },
	{ FeatureCatalog::Id_Palettes, WindowType_PlayerCard },
	{ FeatureCatalog::Id_Palettes, WindowType_PaletteEditor },
	{ FeatureCatalog::Id_Stages, WindowType_Stages },
	{ FeatureCatalog::Id_Stages, WindowType_StageFields },
	{ FeatureCatalog::Id_NetplayWindow, WindowType_Netplay },
	{ FeatureCatalog::Id_Replays, WindowType_Replays },
	{ FeatureCatalog::Id_CharacterArt, WindowType_Misc },
	{ FeatureCatalog::Id_ModPacks, WindowType_Mods },
	{ FeatureCatalog::Id_Training, WindowType_PlayerControl },
};

void CloseHiddenModuleWindows()
{
	for (const ModuleWindow& entry : kModuleWindows)
	{
		if (Features::Shows(entry.module))
			continue;

		IWindow* const window = WindowOf(entry.window);

		if (window != nullptr)
			window->Close();
	}
}

MainTabs::Shown TabContents()
{
	return {
		Features::Shows(FeatureCatalog::Id_Training),
		Features::Shows(FeatureCatalog::Id_Music),
		Features::Shows(FeatureCatalog::Id_VoicesAndSound),
		Features::Shows(FeatureCatalog::Id_Subtitles),
		Features::Shows(FeatureCatalog::Id_NetplayWindow),
		Features::Shows(FeatureCatalog::Id_GamePatches),
		Features::Shows(FeatureCatalog::Id_Replays),
		Features::Shows(FeatureCatalog::Id_ModPacks),
	};
}

void Description(const char* text)
{
	UiText::Muted("%s", text);
}

void DrawLogCounts()
{
	const LogRing& history = GetLogHistory();
	const uint32_t errors = history.Count(LogLevel::Error);
	const uint32_t warnings = history.Count(LogLevel::Warn);

	if (errors == 0 && warnings == 0)
	{
		Description("Every message of this session, with filters. Nothing went wrong so far.");
		return;
	}

	UiText::Warn("%u error(s) and %u warning(s) this session. Open the log to see them.", errors, warnings);
}

}

MainWindow::MainWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
{
}

MainWindow::~MainWindow()
{
	ReleaseLogo();
}

void MainWindow::OnClosed()
{
	ReleaseLogo();
}

void MainWindow::ReleaseLogo()
{
	if (m_logo != nullptr)
	{
		TextureGraveyard::Bury(m_logo);
		m_logo = nullptr;
	}

	m_logoTried = false;
}

void MainWindow::EnsureLogo()
{
	if (m_logoTried)
		return;

	IDirect3DDevice9* const device = DeviceHooks::GetDevice();

	if (device == nullptr)
		return;

	m_logoTried = true;

	const HMODULE module = GetModModuleHandle();

	if (module == nullptr)
		return;

	const HRSRC found = FindResourceA(module, "MIKA_PNG", reinterpret_cast<LPCSTR>(RT_RCDATA));

	if (found == nullptr)
		return;

	const DWORD size = SizeofResource(module, found);
	const HGLOBAL loaded = LoadResource(module, found);

	if (size == 0 || loaded == nullptr)
		return;

	const void* const raw = LockResource(loaded);

	if (raw == nullptr)
		return;

	const auto* const bytes = static_cast<const uint8_t*>(raw);
	std::vector<uint8_t> blob(bytes, bytes + size);
	ImageDecode::Image image;

	if (!ImageDecode::Decode(blob, image) || image.width <= 0 || image.height <= 0)
		return;

	IDirect3DTexture9* texture = nullptr;

	if (FAILED(device->CreateTexture(image.width, image.height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
		&texture, nullptr)))
	{
		return;
	}

	D3DLOCKED_RECT locked = {};

	if (FAILED(texture->LockRect(0, &locked, nullptr, 0)))
	{
		texture->Release();
		return;
	}

	const size_t rowBytes = static_cast<size_t>(image.width) * 4;

	for (int y = 0; y < image.height; ++y)
	{
		memcpy(static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch,
			image.pixels.data() + static_cast<size_t>(y) * rowBytes, rowBytes);
	}

	texture->UnlockRect(0);
	m_logo = texture;
}

void MainWindow::BeforeDraw()
{
	const ImGuiStyle& style = ImGui::GetStyle();

	const float titleWidth = ImGui::CalcTextSize(m_title.c_str()).x;
	const float decorations = ImGui::GetFontSize() * 2.0f + style.FramePadding.x * 4.0f +
		style.ItemInnerSpacing.x * 2.0f;

	const float base = ImGui::GetFontSize() * kBaseWidthInFonts;

	const float ceiling = ImGui::GetIO().DisplaySize.y;

	ImGui::SetNextWindowSizeConstraints(ImVec2(max(titleWidth + decorations, base), 0.0f),
		ImVec2(FLT_MAX, ceiling > 0.0f ? ceiling : FLT_MAX));

	ImGui::SetNextWindowSize(ImVec2(base, 0.0f), ImGuiCond_FirstUseEver);
}

void MainWindow::Draw()
{
	DrawPlayerCount();
	DrawSteamFolderWarning();
	DrawGameBuildWarning();
	DrawTabs();
}

void MainWindow::DrawPlayerCount()
{
	EnsureLogo();

	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const float availW = ImGui::GetContentRegionAvail().x;
	const float badgeSide = Ui::Scaled(28.0f);
	const float gap = Ui::Scaled(10.0f);
	const ImVec2 badgeMax(pos.x + badgeSide, pos.y + badgeSide);

	if (m_logo != nullptr)
	{
		draw->AddImageRounded(
			static_cast<ImTextureID>(reinterpret_cast<intptr_t>(m_logo)),
			pos, badgeMax,
			ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
			IM_COL32_WHITE, Ui::Scaled(4.0f));
	}
	else
	{
		draw->AddRectFilled(pos, badgeMax, ImGui::GetColorU32(ModStyle::kAccent), Ui::Scaled(5.0f));

		const ImVec2 markSize = BoldText::Size("U2");
		BoldText::Draw(draw,
			ImVec2(pos.x + (badgeSide - markSize.x) * 0.5f, pos.y + (badgeSide - markSize.y) * 0.5f),
			ImGui::GetColorU32(ModStyle::kAccentText), "U2");
	}

	const char* const title = "UNI2 IMPROVEMENT MOD";
	const ImVec2 titlePos(pos.x + badgeSide + gap, pos.y + (badgeSide - ImGui::GetFontSize()) * 0.5f);
	BoldText::Draw(draw, titlePos, ImGui::GetColorU32(ModStyle::kText), title);

	char status[96] = {};
	const bool onlineKnown = PlayerCount::IsKnown();

	if (onlineKnown)
		sprintf_s(status, "%d online", PlayerCount::Get());
	else
		strncpy_s(status, PlayerCount::GetStatusText(), _TRUNCATE);

	const ImVec2 statusSize = ImGui::CalcTextSize(status);
	const float padX = Ui::Scaled(9.0f);
	const float padY = Ui::Scaled(3.0f);
	const float dotR = Ui::Scaled(3.5f);
	const float dotGap = onlineKnown ? (dotR * 2.0f + Ui::Scaled(6.0f)) : 0.0f;
	const float pillW = statusSize.x + dotGap + padX * 2.0f;
	const float pillH = statusSize.y + padY * 2.0f;
	const ImVec2 pillMin(pos.x + availW - pillW, pos.y + (badgeSide - pillH) * 0.5f);
	const ImVec2 pillMax(pillMin.x + pillW, pillMin.y + pillH);

	if (pillMin.x > titlePos.x + BoldText::Size(title).x + Ui::Scaled(12.0f))
	{
		const ImVec4 pillBg = onlineKnown
			? ImVec4(0.063f, 0.725f, 0.506f, 0.14f)
			: ModStyle::kCard;
		const ImVec4 pillEdge = onlineKnown
			? ImVec4(0.063f, 0.725f, 0.506f, 0.45f)
			: ModStyle::kCardEdge;

		draw->AddRectFilled(pillMin, pillMax, ImGui::GetColorU32(pillBg), pillH * 0.5f);
		draw->AddRect(pillMin, pillMax, ImGui::GetColorU32(pillEdge), pillH * 0.5f);

		if (onlineKnown)
		{
			draw->AddCircleFilled(
				ImVec2(pillMin.x + padX + dotR, (pillMin.y + pillMax.y) * 0.5f),
				dotR, ImGui::GetColorU32(ModStyle::kAccentBright));
		}

		draw->AddText(
			ImVec2(pillMin.x + padX + dotGap, pillMin.y + padY),
			ImGui::GetColorU32(onlineKnown ? ModStyle::kAccentBright : ModStyle::kMuted),
			status);
	}

	ImGui::Dummy(ImVec2(availW, badgeSide + Ui::Scaled(4.0f)));
	ImGui::Separator();
	ImGui::Spacing();
}

void MainWindow::DrawSteamFolderWarning()
{
	const char* const steamFolder = InstallCheck::SteamFolderElsewhere();

	if (steamFolder == nullptr)
		return;

	char text[512] = {};
	sprintf_s(text, "Steam starts the game from another folder, so the mod does not load when you play "
		"from Steam. Install the mod in:\n%s", steamFolder);
	Cards::Problem(text);
}

void MainWindow::DrawGameBuildWarning()
{
	const GameBuild::Age age = GetGameBuildAge();

	if (age == GameBuild::Age::Supported)
		return;

	Cards::Problem(age == GameBuild::Age::Older
		? "This copy of the game is out of date. Game features stay off until it is updated."
		: "The game was updated. Game features stay off until the mod is updated too.");
}

void MainWindow::DrawTabs()
{
	struct Tab
	{
		MainTabs::Tab id;
		const char* label;
		void (MainWindow::*draw)();
		void (*hidden)();
	};

	static constexpr Tab kTabs[] = {
		{ MainTabs::Tab_Training, "Training", &MainWindow::DrawTrainingTab, nullptr },
		{ MainTabs::Tab_Visuals, "Visuals", &MainWindow::DrawVisualsTab, nullptr },
		{ MainTabs::Tab_Audio, "Audio", &MainWindow::DrawAudioTab, nullptr },
		{ MainTabs::Tab_Online, "Online", &MainWindow::DrawOnlineTab, nullptr },
		{ MainTabs::Tab_Mod, "Mod", &MainWindow::DrawModTab, nullptr },
		{ MainTabs::Tab_Debug, "Debug", &MainWindow::DrawDebugTab, nullptr },
		{ MainTabs::Tab_Config, "Config", &MainWindow::DrawConfigTab, &ConfigPanel::Hide },
	};

	CloseHiddenModuleWindows();
	const MainTabs::Shown contents = TabContents();

	if (!ImGui::BeginTabBar("##main", ImGuiTabBarFlags_FittingPolicyShrink))
		return;

	for (const Tab& tab : kTabs)
	{
		if (!MainTabs::Visible(tab.id, contents))
			continue;

		if (!ImGui::BeginTabItem(TrLabel(tab.label)))
		{
			if (tab.hidden != nullptr)
				tab.hidden();

			continue;
		}

		ImGui::Spacing();
		(this->*tab.draw)();
		ImGui::EndTabItem();
	}

	ImGui::EndTabBar();
}

void MainWindow::DrawTrainingTab()
{
	TrainingPanel::Draw();
}

void MainWindow::DrawVisualsTab()
{
	DrawPalettesSection();
	DrawPerformanceSection();
	DrawUni1LookSection();
	DrawStagesSection();
	DrawThemeSection();
	DrawMiscSection();
}

void MainWindow::DrawPalettesSection()
{
	if (!Features::Shows(FeatureCatalog::Id_Palettes))
		return;

	{
		const Cards::Scope card("##paletteEditor");

		if (card)
		{
			LauncherTitle("Palette editor", WindowType_Palette);
			Description("Edit character colours live, import or export PNGs, and save palettes.");
			PalettesPanel::DrawChoosers();
		}
	}

	{
		const Cards::Scope card("##paletteLibrary");

		if (card)
		{
			LauncherTitle("Palette library", WindowType_PaletteLibrary);
			Description("Every saved palette of every character. Put one on a colour or wear it from there.");
		}
	}

	{
		const Cards::Scope card("##nativePalette");

		if (card)
		{
			LauncherTitle("Native Palette", WindowType_NativePalette);
			Description("The game's own colour slots from Customize.");
		}
	}

	{
		const Cards::Scope card("##playerCard");

		if (card)
		{
			LauncherTitle("Player Card", WindowType_PlayerCard);
			Description("Your title, plate and card layers.");
		}
	}

	if (!g_modVals.showLegacyPalettes)
		return;

	const Cards::Scope card("##legacyPalette");

	if (!card)
		return;

	ImGui::TextUnformatted(Tr("Palette (legacy)"));
	Description("The old palette list, kept for older files.");
	PalettesPanel::DrawLegacy();
}

void MainWindow::DrawAudioTab()
{
	DrawMusicSection();
	DrawSoundSection();
	DrawSubtitlesSection();
}

void MainWindow::DrawOnlineTab()
{
	DrawOnlineSection();
	DrawReplaysSection();
	DrawPatchSection();
}

void MainWindow::DrawModTab()
{
	GekkoNetInstall::Draw();
	AddonManager::DrawMainWindowSection();
	DrawModsSection();
}

void MainWindow::DrawDebugTab()
{
	DrawLogSection();
	DrawDebugViewSection();
	DrawRmlSection();
}

void MainWindow::DrawLogSection()
{
	const Cards::Scope card("##log");

	if (!card)
		return;

	LauncherTitle("Log", WindowType_Log);
	DrawLogCounts();

	Description("Always on. Everything goes to one file per session in the Logs folder, kept for 3 days. "
		"Send that file with any bug report.");
}

void MainWindow::DrawDebugViewSection()
{
	const Cards::Scope card("##debugView");

	if (!card)
		return;

	LauncherTitle("Debug view", WindowType_Debug);
	Description("Raw readouts of the game's memory and the search tools used to build the mod. "
		"Ctrl+F1 opens it too.");
}

void MainWindow::DrawRmlSection()
{
	const Cards::Scope card("##rmlui");

	if (!card)
		return;

	const bool showing = RmlHost::IsTestVisible();

	if (Cards::TitleWithToggle("RmlUi test panel", showing))
		RmlHost::SetTestVisible(!showing);

	Description("Shows a panel drawn with RmlUi, the engine planned for add-on screens, and measures its cost per "
		"frame. Turned off, it costs nothing.");

	const RmlHost::Cost cost = RmlHost::FrameCost();

	if (showing && cost.samples > 0)
	{
		UiText::Muted("Update and draw: %.3f ms per frame on average (%d frames), last %.3f ms", cost.averageMs,
			cost.samples, cost.lastMs);
	}

	UiText::Muted("Status: %s", RmlHost::StatusText());
}

void MainWindow::DrawConfigTab()
{
	ConfigPanel::Draw();
}

void MainWindow::DrawMusicSection()
{
	if (!Features::Shows(FeatureCatalog::Id_Music))
		return;

	const Cards::Scope card("##music");

	if (!card)
		return;

	LauncherTitle("Music", WindowType_Music);
	Description("Soundpacks, the track list and what plays where.");

	if (!BgmControl::IsHooked())
	{
		UiText::Warn("Music control is not active: %s", BgmControl::GetStatusText());
		return;
	}

	if (ImGui::Checkbox(TrLabel("Keep the menu music playing"), &g_modVals.keepMenuMusic))
		Settings::SaveInt("Music", "KeepMenuMusic", g_modVals.keepMenuMusic ? 1 : 0);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Normally the menu music starts over every time you come back from "
			"Options, Customize or Gallery. Turn this on to keep the same track playing across "
			"those screens."));
	}

	char playing[224] = {};

	if (!BgmNames::Describe(BgmControl::Current(), playing, sizeof(playing)))
		strncpy_s(playing, "silence", _TRUNCATE);

	UiText::Muted("Playing: %s", playing);
}

void MainWindow::DrawSoundSection()
{
	if (!Features::Shows(FeatureCatalog::Id_VoicesAndSound))
		return;

	const Cards::Scope card("##sound");

	if (!card)
		return;

	LauncherTitle("Voices and sound", WindowType_Sound);
	Description("Swap a character's voice, shared sound effects or MBTL announcers.");
	UiText::Muted("%s", SoundPacks::StatusText());

	m_soundEffectsImport.Draw();

	if (ImGui::Checkbox(TrLabel("Gordeau's voice from the Wagner fight"), &g_modVals.gordeauRivalVoice))
		Settings::SaveInt("Sounds", "GordeauRivalVoice", g_modVals.gordeauRivalVoice ? 1 : 0);

	UiText::Help("Gordeau has a second set of battle lines, normally heard only against Wagner. Turn this on to hear it "
		"against everyone. Only you hear it. Applies from the next match. Default: off.");
}

void MainWindow::DrawSubtitlesSection()
{
	if (!Features::Shows(FeatureCatalog::Id_Subtitles))
		return;

	const Cards::Scope card("##subtitles");

	if (!card)
		return;

	LauncherTitle("Subtitles", WindowType_Subtitles);
	Description("On-screen lines for what each character says.");

	if (!g_modVals.subtitles)
	{
		UiText::Muted("Subtitles are off.");
		return;
	}

	UiText::Good("Subtitles are on. %d line(s) shown so far.", SubtitleWatch::Shows());
}

void MainWindow::DrawPerformanceSection()
{
	const Cards::Scope card("##performance");

	if (!card)
		return;

	if (LauncherTitle("Performance and graphics", WindowType_Performance) == nullptr)
	{
		UiText::Warn("The performance editor could not be created.");
		return;
	}

	Description("Resolution, shaders, frame pacing and POTATO MODE.");
}

void MainWindow::DrawPatchSection()
{
	if (!Features::Shows(FeatureCatalog::Id_GamePatches))
		return;

	const Cards::Scope card("##patches");

	if (!card)
		return;

	LauncherTitle("Game patches", WindowType_Patches);
	Description("An older version's battle data, so its replays play back right.");

	const GamePatches::Patch* const active = GamePatches::Get(GamePatches::ActiveIndex());

	if (active == nullptr)
		UiText::Muted("Playing the installed game.");
	else
		UiText::Good("Playing %s.", active->name.c_str());

	PatchOptions::DrawLegacy();
}

void MainWindow::DrawUni1LookSection()
{
	if (!Features::Shows(FeatureCatalog::Id_GamePatches))
		return;

	const Cards::Scope card("##uni1Look");

	if (!card)
		return;

	Cards::Title(TrKey("UNI1 look"));
	Description("UNI1's effects and HUD while playing UNI2. The UNI1 patches already use them.");
	PatchOptions::DrawUni1Look();
}

void MainWindow::DrawThemeSection()
{
	if (ScreenDirector::kOnHold)
		return;

	const Cards::Scope card("##theme");

	if (!card)
		return;

	LauncherTitle("Theme", WindowType_Theme);
	Description("Another French-Bread game's screens over UNI2's.");

	const ScreenTheme::Theme* const theme = ScreenTheme::Active();

	if (theme == nullptr)
	{
		UiText::Muted("Using UNI2's screens.");
		return;
	}

	UiText::Good("Applied: %s", theme->name.c_str());
	UiText::Muted("%s", ScreenDirector::StatusText());
}

void MainWindow::DrawStagesSection()
{
	if (!Features::Shows(FeatureCatalog::Id_Stages))
		return;

	const Cards::Scope card("##stages");

	if (!card)
		return;

	LauncherTitle("Stages", WindowType_Stages);
	Description("Hidden stages, and stages from other French-Bread games you have.");
	UiText::Good("%d/%d stages.", StageLibrary::Total(), BgCeiling::Numbers());
}

void MainWindow::DrawOnlineSection()
{
	if (!Features::Shows(FeatureCatalog::Id_NetplayWindow))
		return;

	const Cards::Scope card("##online");

	if (!card)
		return;

	LauncherTitle("Netplay", WindowType_Netplay);
	Description("Rollback, ping, the room, your match history and privacy.");

	if (g_modVals.censorNames)
		UiText::Good("Opponent names are being replaced with \"%s\".", NameCensor::Mask());
}

void MainWindow::DrawReplaysSection()
{
	if (!Features::Shows(FeatureCatalog::Id_Replays))
		return;

	const Cards::Scope card("##replays");

	if (!card)
		return;

	LauncherTitle("Replays", WindowType_Replays);
	Description("Browse, search, watch and export saved replay files.");

	const int count = static_cast<int>(ReplayFiles::ListFiles().size());

	if (count > 0)
		UiText::Muted("%d replay file(s) saved.", count);
	else
		UiText::Muted("No replay files yet.");
}

void MainWindow::DrawMiscSection()
{
	if (!Features::Shows(FeatureCatalog::Id_CharacterArt))
		return;

	const Cards::Scope card("##misc");

	if (!card)
		return;

	LauncherTitle("Character art", WindowType_Misc);
	Description("Alternate character art for character select, versus, battle gauge and menus.");
}


void MainWindow::DrawModsSection()
{
	if (!Features::Shows(FeatureCatalog::Id_ModPacks))
		return;

	const Cards::Scope card("##mods");

	if (!card)
		return;

	LauncherTitle("Mods", WindowType_Mods);
	Description("Folders in UNI2-IM\\Packs that replace game files.");

	if (ModPacks::Count() > 0)
	{
		UiText::Good("%d of %d mod(s) on, %d file(s).", ModPacks::EnabledCount(), ModPacks::Count(),
			ModPacks::FileCount());
	}

	if (ModPacks::IssueCount() > 0)
		UiText::Warn("%d problem(s) need attention. The mods marked (!) say why.", ModPacks::IssueCount());
}
