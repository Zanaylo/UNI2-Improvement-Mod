#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Windows/PerformanceWindow.h"

#include "Core/Boot/ProcessTuning.h"
#include "Core/Profiler.h"
#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/utils.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Device/Dxvk.h"
#include "D3D9/Device/GraphicsWrapper.h"
#include "Core/Config/Features.h"
#include "D3D9/Device/PresentTuning.h"
#include "D3D9/Device/RenderTargetPool.h"
#include "D3D9/Device/ScaledTargets.h"
#include "Game/Audio/SoundStatusCache.h"
#include "Game/Engine/AsyncCgFree.h"
#include "Game/Engine/Camera.h"
#include "Game/Display/DisplaySync.h"
#include "Game/Display/EngineQuality.h"
#include "Game/Display/Improvements.h"
#include "Game/Display/InternalResolution.h"
#include "Game/Display/MenuFrameRate.h"
#include "Game/Display/PotatoMode.h"
#include "Game/Display/PotatoStage.h"
#include "Game/Display/SceneLayer.h"
#include "Game/Display/SceneLookLevels.h"
#include "Game/Display/SceneLooks.h"
#include "Game/Display/StageResolution.h"
#include "Game/Display/StageSteps.h"
#include "Game/Display/PumpWait.h"
#include "Overlay/Widgets/UiText.h"
#include "Overlay/Panels/GraphicsPanel.h"
#include "Training/Meter/InputLagMeter.h"
#include "Training/StageColor.h"
#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"

#include <cstdarg>
#include <cstdio>
#include <vector>

namespace {

constexpr float kHistogramHeight = 110.0f;
constexpr float kDefaultWidth = 780.0f;
constexpr float kDefaultHeight = 600.0f;
constexpr float kDisplaySyncLeadMinMs = 1.0f;
constexpr float kDisplaySyncLeadMaxMs = 15.0f;
constexpr float kDisplaySyncBiasMinMs = 0.0f;
constexpr float kDisplaySyncBiasMaxMs = 12.0f;

const ImVec4 kGoodColour = ImVec4(0.45f, 0.80f, 0.50f, 1.0f);

void DrawLookChoice(const char* label, int level, const char* (*name)(int), void (*apply)(int))
{
	ImGui::PushID(label);
	ImGui::TextUnformatted(Tr(label));

	for (int candidate = 0; candidate < SceneLookLevels::kCount; ++candidate)
	{
		ImGui::SameLine();
		ImGui::PushID(candidate);

		if (ImGui::RadioButton(TrLabel(name(candidate)), level == candidate) && candidate != level)
			apply(candidate);

		ImGui::PopID();
	}

	ImGui::PopID();
}

void DrawSceneLooks()
{
	DrawLookChoice("Characters", SceneLooks::GetCharacterLevel(), &SceneLookLevels::CharacterName,
		&SceneLooks::ApplyCharacter);
	UiText::Help("Smooth softens the edges of the character art. Pixels shows the art's original pixels, enlarged. "
		"Applies right away.");

	DrawLookChoice("Text", SceneLooks::GetTextLevel(), &SceneLookLevels::TextName, &SceneLooks::ApplyText);
	UiText::Help("Smooth draws the game's text like the frame meter. Sharp gives it hard edges. Applies right away.");
}
const ImVec4 kWarnColour = ImVec4(0.95f, 0.55f, 0.45f, 1.0f);

struct Option
{
	bool* value;
	const char* key;
	const char* label;
	const char* summary;
	const char* help;
};

const Option kOptions[] = {
	{
		&g_modVals.timerResolution,
		"TimerResolution",
		TrKey("Keep the Windows timer at 1 ms"),
		TrKey("Fixes the slowdown after an alt-tab. No downside."),
		TrKey("Windows takes the 1 ms timer away from the game while it is in the background, so after "
		"an alt-tab the engine can sleep 15.6 ms instead of 1. This keeps the 1 ms timer and asks "
		"for it again when you come back."),
	},
	{
		&g_modVals.powerThrottlingOptOut,
		"PowerThrottlingOptOut",
		TrKey("Stop Windows throttling the game in the background"),
		TrKey("The other half of the same fix. Uses a bit more power while the game is in the background."),
		TrKey("Windows moves background apps to the slow cores and limits their timer. This keeps the "
		"game on the fast cores and keeps the 1 ms timer above."),
	},
	{
		&g_modVals.backgroundFullSpeed,
		"BackgroundFullSpeed",
		TrKey("Keep online matches at full speed in the background"),
		TrKey("Watching or playing online, the game keeps 60 fps while you are in another window."),
		TrKey("While you are in a room or a match and the game is not the active window, it gets a higher "
		"CPU and GPU priority, and when you watch a match and fall behind it skips showing the frames it "
		"runs to catch up. Everything goes back to normal when you return. Game default: off."),
	},
	{
		&g_modVals.pumpWait,
		"PumpWait",
		TrKey("Wake the input thread right away"),
		TrKey("Removes a wait from every frame and fixes the slowdown after an alt-tab. No CPU cost."),
		TrKey("Every frame, the game waits for its input thread, which sleeps 1 ms at a time. After an "
		"alt-tab that sleep can grow to 15 ms.\n\n"
		"This wakes the input thread as soon as the game needs it. It costs no CPU and does not "
		"patch game code."),
	},
	{
		&g_modVals.displaySync,
		"DisplaySync",
		TrKey("Line frames up with the screen"),
		TrKey("Smoother motion with vsync off, without adding input lag."),
		TrKey("Times every frame to reach the screen just before it refreshes, so no frame is shown twice "
		"or skipped. Needs a 60 Hz or 120 Hz screen. Game default: off."),
	},
	{
		&g_modVals.soundVolumeBackground,
		"SoundVolumeBackground",
		TrKey("Set sound volumes in the background"),
		TrKey("Removes the half-second freeze on the title screen."),
		TrKey("The game changes the volume of every loaded sound one by one, and each change takes about 3 ms, "
		"which freezes the picture. This hands those changes to a background thread. A sound that starts "
		"right then can play at its old volume for a moment. Game default: off."),
	},
	{
		&g_modVals.gameThreadPriority,
		"GameThreadPriority",
		TrKey("Boost game thread scheduling (MMCSS)"),
		TrKey("Keeps the game thread from being preempted by background apps."),
		TrKey("Registers the game's render thread with Windows Multimedia Class Scheduler (Games) so frame "
		"deadlines are less likely to slip under CPU load. Default: on."),
	},
	{
		&g_modVals.skipPostPresentSleep,
		"SkipPostPresentSleep",
		TrKey("Skip redundant post-frame sleeps"),
		TrKey("Removes ~2 ms of jitter between Present and the next input read."),
		TrKey("The engine calls Sleep(1) twice after Present even though its frame limiter already paces every "
		"frame. Skipping them while the window is visible tightens frame pacing and DelayBias. Default: on."),
	},
	{
		&g_modVals.hybridFrameWait,
		"HybridFrameWait",
		TrKey("Use a hybrid high-resolution frame wait"),
		TrKey("Replaces the engine's 100% CPU busy-wait loop with a high-res timer and short final spin."),
		TrKey("Uses a high-resolution Windows waitable timer until 1.5 ms before the frame deadline, then "
		"finishes with a yielded spin loop for microsecond accuracy without burning a full CPU core. Default: on."),
	},
	{
		&g_modVals.soundStatusCache,
		"SoundStatusCache",
		TrKey("Cache sound voice playback status"),
		TrKey("Avoids DirectSound kernel lock stalls when sound effects start mid-match."),
		TrKey("Tracks DirectSound Play and Stop calls so the engine's voice lookup does not hit DirectSound's "
		"kernel lock on idle voices every time a sound effect plays. Default: on."),
	},
	{
		&g_modVals.asyncCgFree,
		"AsyncCgFree",
		TrKey("Free sprite memory in the background"),
		TrKey("Removes the ~80 ms freeze when leaving a match."),
		TrKey("The game frees up to 6,000 sprite heap allocations one by one on the game thread at match exit. "
		"This hands those frees to a background worker thread. Default: on."),
	},
	{
		&g_modVals.renderTargetPool,
		"RenderTargetPool",
		TrKey("Reuse battle render targets"),
		TrKey("Removes the ~130 ms freeze when entering a match or Training."),
		TrKey("Keeps battle render targets and depth surfaces in a pool between matches instead of destroying "
		"and recreating them every time a fight starts. Cleared automatically on device reset. Default: on."),
	},
	{
		&g_modVals.menu120Fps,
		"Menu120Fps",
		TrKey("Run offline menus at 120 fps (experimental)"),
		TrKey("Interpolates menu UI at 120 fps without 2x speed-up; matches and online stay at 60 fps."),
		TrKey("Halves the menu frame period while scaling Pani (.pat) animation steps by 0.5x and keeping "
		"directional auto-repeat at 60 Hz. Automatically locks back to 60 fps as soon as a match, replay, "
		"or online mode begins. Keep the game's VSync off if your screen is 60 Hz. Default: off."),
	},
	{
		&g_modVals.restoreFullscreenOptimizations,
		"RestoreFullscreenOptimizations",
		TrKey("Undo \"Disable fullscreen optimizations\""),
		TrKey("Keeps exclusive fullscreen at 60 fps. Applies from the next start."),
		TrKey("With that Windows compatibility option ticked for the game, exclusive fullscreen can drop to "
		"30 fps. This unticks it for you when the game starts. Default: on."),
	},
};

using UiText::Help;
using UiText::Muted;
using UiText::Warn;

void SaveVideo(const char* key, int value)
{
	Settings::SaveInt("Video", key, value);
}

bool MillisecondsSlider(const char* label, const char* key, float* value, float min, float max)
{
	ImGui::SliderFloat(TrLabel(label), value, min, max, "%.1f ms");

	if (!ImGui::IsItemDeactivatedAfterEdit())
		return false;

	Settings::SaveFloat("Video", key, *value);
	return true;
}

void DeltaText(double now, double before)
{
	if (before <= 0.0)
	{
		ImGui::TextDisabled("-");
		return;
	}

	const double delta = now - before;
	const ImVec4 colour = delta == 0.0 ? ImVec4(0.7f, 0.7f, 0.7f, 1.0f)
		: delta < 0.0 ? kGoodColour : kWarnColour;

	ImGui::TextColored(colour, Tr("%+.2f ms (%+.0f%%)"), delta, delta / before * 100.0);
}

void StatRow(const char* name, double now, double before, bool hasBaseline)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(Tr(name));

	ImGui::TableNextColumn();
	if (hasBaseline)
		ImGui::Text(Tr("%.2f ms"), before);
	else
		ImGui::TextDisabled("-");

	ImGui::TableNextColumn();
	ImGui::Text(Tr("%.2f ms"), now);

	ImGui::TableNextColumn();
	if (hasBaseline)
		DeltaText(now, before);
	else
		ImGui::TextDisabled("-");
}

const char* SwapEffectName(UINT swapEffect)
{
	switch (swapEffect)
	{
	case D3DSWAPEFFECT_DISCARD: return "Discard";
	case D3DSWAPEFFECT_FLIP: return "Flip";
	case D3DSWAPEFFECT_COPY: return "Copy";
	case D3DSWAPEFFECT_OVERLAY: return "Overlay";
	case D3DSWAPEFFECT_FLIPEX: return "Flip ex";
	default: return "Unknown";
	}
}

void DrawIntervalTable(const char* title, const Profiler::Stats& now, const Profiler::Stats& before,
	bool hasBaseline, bool withSpread)
{
	ImGui::SeparatorText(title);

	if (!ImGui::BeginTable(title, 4,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
	{
		return;
	}

	ImGui::TableSetupColumn(Tr("What"));
	ImGui::TableSetupColumn(Tr("Baseline"));
	ImGui::TableSetupColumn(Tr("Now"));
	ImGui::TableSetupColumn(Tr("Change"));
	ImGui::TableHeadersRow();

	StatRow("Median", now.medianMs, before.medianMs, hasBaseline);

	if (withSpread)
	{
		StatRow("Spread (standard deviation)", now.stddevMs, before.stddevMs, hasBaseline);
		StatRow("Average distance from target", now.madMs, before.madMs, hasBaseline);
	}

	StatRow("99th percentile", now.p99Ms, before.p99Ms, hasBaseline);
	StatRow("Worst", now.maxMs, before.maxMs, hasBaseline);
	StatRow("Average", now.averageMs, before.averageMs, hasBaseline);

	if (withSpread)
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(Tr("Within 0.5 ms of 16.67 ms"));
		ImGui::TableNextColumn();

		if (hasBaseline)
			ImGui::Text("%.0f%%", before.onTargetPercent);
		else
			ImGui::TextDisabled("-");

		ImGui::TableNextColumn();
		ImGui::Text("%.0f%%", now.onTargetPercent);
		ImGui::TableNextColumn();

		if (hasBaseline)
		{
			const double delta = now.onTargetPercent - before.onTargetPercent;
			ImGui::TextColored(delta >= 0.0 ? kGoodColour : kWarnColour, "%+.0f%%", delta);
		}
		else
		{
			ImGui::TextDisabled("-");
		}
	}

	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(Tr("Frames over 20 ms"));
	ImGui::TableNextColumn();

	if (hasBaseline)
		ImGui::Text(Tr("%d of %d"), before.slowFrames, before.samples);
	else
		ImGui::TextDisabled("-");

	ImGui::TableNextColumn();
	ImGui::Text(Tr("%d of %d"), now.slowFrames, now.samples);
	ImGui::TableNextColumn();
	ImGui::TextDisabled("-");

	ImGui::EndTable();
}

void DrawHistogram()
{
	float values[Profiler::kHistogramBuckets] = {};
	float peak = 1.0f;

	for (int i = 0; i < Profiler::kHistogramBuckets; ++i)
	{
		values[i] = static_cast<float>(Profiler::GetHistogramBucket(i));

		if (values[i] > peak)
			peak = values[i];
	}

	ImGui::PlotHistogram("##frameinterval", values, Profiler::kHistogramBuckets, 0, nullptr, 0.0f,
		peak, ImVec2(-1.0f, Ui::Scaled(kHistogramHeight)));

	Muted("Every frame since the last reset, in 1 ms steps from 0 to 40 ms. Dropped frames show up "
		"as a tail on the right.");
}

void DrawFineHistogram()
{
	float values[Profiler::kFineBuckets] = {};
	float peak = 1.0f;

	for (int i = 0; i < Profiler::kFineBuckets; ++i)
	{
		values[i] = static_cast<float>(Profiler::GetFineHistogramBucket(i));

		if (values[i] > peak)
			peak = values[i];
	}

	ImGui::PlotHistogram("##fineinterval", values, Profiler::kFineBuckets, 0, nullptr, 0.0f, peak,
		ImVec2(-1.0f, Ui::Scaled(kHistogramHeight)));

	const double base = Profiler::GetFineHistogramBaseMs();
	Muted("The same frames in 0.25 ms steps from %.2f to %.2f ms. Smooth play is one spike in the "
		"middle. Two spikes on either side is judder, and the median hides it.",
		base, base + Profiler::kFineBuckets * Profiler::kFineBucketMs);

	double firstMs = 0.0;
	double secondMs = 0.0;
	double separationMs = 0.0;

	if (Profiler::FindModes(firstMs, secondMs, separationMs))
	{
		Warn("Two clusters, %.2f ms and %.2f ms, %.2f ms apart. Frames land on either side of the "
			"target instead of on it.", firstMs, secondMs, separationMs);
	}
}

void DrawSections(bool hasBaseline)
{
	ImGui::SeparatorText(Tr("Where the frame time goes"));

	Muted("The mod's work in milliseconds, averaged over recent frames. oPresent and "
		"oFrameUpdate are the game itself, shown for comparison.");

	if (!ImGui::BeginTable("##sections", 4,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
	{
		return;
	}

	ImGui::TableSetupColumn(Tr("Section"));
	ImGui::TableSetupColumn(Tr("Baseline"));
	ImGui::TableSetupColumn(Tr("Now"));
	ImGui::TableSetupColumn(Tr("Change"));
	ImGui::TableHeadersRow();

	for (int i = 0; i < Profiler::Section_COUNT; ++i)
	{
		const Profiler::Section section = static_cast<Profiler::Section>(i);
		const double now = Profiler::GetSectionMs(section);
		const double before = Profiler::GetBaselineSectionMs(section);

		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(Profiler::GetSectionName(section));

		ImGui::TableNextColumn();
		if (hasBaseline)
			ImGui::Text("%.3f", before);
		else
			ImGui::TextDisabled("-");

		ImGui::TableNextColumn();
		ImGui::Text("%.3f", now);

		ImGui::TableNextColumn();
		if (hasBaseline && before > 0.0)
			DeltaText(now, before);
		else
			ImGui::TextDisabled("-");
	}

	ImGui::EndTable();
}

void BuildBaselineLabel(char* out, size_t size)
{
	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();

	sprintf_s(out, size, "%s %u Hz, %u buffer(s), vsync %s, timer %d, throttling %d, pump %d",
		present.Windowed ? "windowed" : "fullscreen",
		present.FullScreen_RefreshRateInHz, present.BackBufferCount,
		present.PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE ? "off" : "on",
		g_modVals.timerResolution ? 1 : 0, g_modVals.powerThrottlingOptOut ? 1 : 0,
		g_modVals.pumpWait ? 1 : 0);
}

void ApplyPreset(bool timer, bool throttling, bool pump)
{
	g_modVals.timerResolution = timer;
	g_modVals.powerThrottlingOptOut = throttling;
	g_modVals.pumpWait = pump;

	g_modVals.displayTuning = true;
	g_modVals.extraBackBuffer = false;
	g_modVals.fullscreenRefreshHz = 0;

	SaveVideo("TimerResolution", timer ? 1 : 0);
	SaveVideo("PowerThrottlingOptOut", throttling ? 1 : 0);
	SaveVideo("PumpWait", pump ? 1 : 0);
	SaveVideo("DisplayTuning", 1);
	SaveVideo("ExtraBackBuffer", 0);
	SaveVideo("FullscreenRefreshHz", 0);
}

bool VsyncIsOn(const D3DPRESENT_PARAMETERS& present)
{
	return present.PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE;
}

const char* VsyncLabel(const D3DPRESENT_PARAMETERS& present)
{
	if (!VsyncIsOn(present))
		return "vsync off";

	if (PresentTuning::TurnedVsyncOn())
		return "vsync on (by \"No tearing in exclusive fullscreen\")";

	return "vsync on";
}

constexpr DWORD kRefreshIntervalMs = 250;

bool ShouldRefresh(DWORD& lastTick)
{
	const DWORD now = GetTickCount();

	if (lastTick != 0 && now - lastTick < kRefreshIntervalMs)
		return false;

	lastTick = now;
	return true;
}

struct ModeListKey
{
	UINT adapter;
	UINT width;
	UINT height;
	D3DFORMAT format;

	bool operator==(const ModeListKey& other) const
	{
		return adapter == other.adapter && width == other.width && height == other.height && format == other.format;
	}
};

void CollectRefreshRates(IDirect3D9* d3d9, UINT adapter, std::vector<UINT>& out)
{
	out.clear();

	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();
	const UINT modeCount = d3d9->GetAdapterModeCount(adapter, present.BackBufferFormat);

	for (UINT i = 0; i < modeCount; ++i)
	{
		D3DDISPLAYMODE mode = {};
		if (FAILED(d3d9->EnumAdapterModes(adapter, present.BackBufferFormat, i, &mode)))
			continue;

		if (mode.Width != present.BackBufferWidth || mode.Height != present.BackBufferHeight)
			continue;

		bool seen = false;
		for (const UINT rate : out)
			seen = seen || rate == mode.RefreshRate;

		if (!seen && mode.RefreshRate != 0)
			out.push_back(mode.RefreshRate);
	}
}

const std::vector<UINT>& RefreshRates()
{
	static std::vector<UINT> rates;
	static ModeListKey listed = {};
	static bool filled = false;

	IDirect3DDevice9* const device = DeviceHooks::GetDevice();

	if (device == nullptr)
		return rates;

	D3DDEVICE_CREATION_PARAMETERS creation = {};
	const UINT adapter = SUCCEEDED(device->GetCreationParameters(&creation))
		? creation.AdapterOrdinal : D3DADAPTER_DEFAULT;

	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();
	const ModeListKey wanted = { adapter, present.BackBufferWidth, present.BackBufferHeight, present.BackBufferFormat };

	if (filled && listed == wanted)
		return rates;

	IDirect3D9* d3d9 = nullptr;

	if (FAILED(device->GetDirect3D(&d3d9)) || d3d9 == nullptr)
		return rates;

	CollectRefreshRates(d3d9, adapter, rates);
	d3d9->Release();

	listed = wanted;
	filled = true;
	return rates;
}

}

PerformanceWindow::PerformanceWindow(const std::string& title, bool closable,
	ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
{
}

void PerformanceWindow::BeforeDraw()
{
	const ImGuiViewport* const viewport = ImGui::GetMainViewport();

	const float width = Ui::Scaled(kDefaultWidth);
	const float height = Ui::Scaled(kDefaultHeight);

	ImGui::SetNextWindowSize(ImVec2(width < viewport->WorkSize.x ? width : viewport->WorkSize.x,
		height < viewport->WorkSize.y ? height : viewport->WorkSize.y), ImGuiCond_FirstUseEver);

	ImGui::SetNextWindowSizeConstraints(Ui::Scaled(440.0f, 280.0f), viewport->WorkSize);
}

void PerformanceWindow::Draw()
{
	if (!ImGui::BeginTabBar("##performance"))
		return;

	const bool graphics = Features::Shows(FeatureCatalog::Id_Graphics);

	if (ImGui::BeginTabItem(TrLabel("Performance")))
	{
		DrawPerformanceTab();
		ImGui::EndTabItem();
	}

	if (graphics && ImGui::BeginTabItem(TrLabel("POTATO MODE")))
	{
		DrawPotatoTab();
		ImGui::EndTabItem();
	}

	if (graphics && !PotatoMode::IsActive() && ImGui::BeginTabItem(TrLabel("Improvements")))
	{
		DrawImprovementsTab();
		ImGui::EndTabItem();
	}

	if (graphics && ImGui::BeginTabItem(TrLabel("Shaders")))
	{
		GraphicsPanel::DrawShadersTab();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("dgVoodoo")))
	{
		GraphicsPanel::DrawDgVoodoo();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("DXVK")))
	{
		GraphicsPanel::DrawDxvk();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Metrics")))
	{
		DrawMetricsTab();
		ImGui::EndTabItem();
	}

	ImGui::EndTabBar();
}


void PerformanceWindow::DrawWhatIsHappening()
{
	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();

	if (present.BackBufferWidth == 0)
	{
		Warn("No Direct3D device found. Something else is wrapping Direct3D, so the display "
			"settings below do nothing.");
		return;
	}

	ImGui::Text(Tr("%ux%u %s, %s, %u back buffer(s)"), present.BackBufferWidth, present.BackBufferHeight,
		present.Windowed ? "windowed" : "exclusive fullscreen",
		VsyncLabel(present), present.BackBufferCount);

	if (!present.Windowed)
	{
		ImGui::SameLine();
		ImGui::Text(Tr("at %u Hz"), present.FullScreen_RefreshRateInHz);
	}

	static DWORD stateTick = 0;
	static double fps = 0.0;

	if (ShouldRefresh(stateTick))
		fps = Profiler::GetPresentedFps();

	if (fps > 0.0)
		ImGui::Text(Tr("Presenting %.1f frames a second"), fps);

	if (present.Windowed)
	{
		Muted("In a window, Windows handles the display, so the display settings below do nothing. "
			"Pick fullscreen in the game's Video menu.");
	}

	if (!present.Windowed && VsyncIsOn(present) && present.FullScreen_RefreshRateInHz % 60 != 0)
	{
		Warn("%u Hz cannot show 60 frames a second evenly, so with vsync on frames stutter. Pick a "
			"refresh rate below that divides by 60, or turn off the game's vsync.",
			present.FullScreen_RefreshRateInHz);
	}

}

bool PerformanceWindow::DrawOptions()
{
	bool changed = false;

	for (const Option& option : kOptions)
	{
		ImGui::PushID(option.key);

		if (ImGui::Checkbox(TrLabel(option.label), option.value))
		{
			SaveVideo(option.key, *option.value ? 1 : 0);
			changed = true;
		}

		Help(option.help);

		ImGui::Indent();
		Muted("%s", option.summary);
		ImGui::Unindent();

		ImGui::PopID();
	}

	if (g_modVals.displaySync)
	{
		ImGui::Indent();
		Muted("%s", DisplaySync::GetStatusText());
		ImGui::Unindent();
	}

	if (g_modVals.menu120Fps)
	{
		ImGui::Indent();
		Muted("Menu 120 fps: %s", MenuFrameRate::StatusText());
		ImGui::Unindent();
	}

	return changed;
}

bool PerformanceWindow::DrawDisplayGroup()
{
	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();
	const bool windowed = present.Windowed != FALSE;
	const bool vsync = VsyncIsOn(present);

	if (!ImGui::CollapsingHeader(TrLabel("Display")))
		return false;

	bool changed = false;

	ImGui::BeginDisabled(windowed);

	if (ImGui::Checkbox(TrLabel("Let the mod pick the display settings"), &g_modVals.displayTuning))
	{
		SaveVideo("DisplayTuning", g_modVals.displayTuning ? 1 : 0);
		changed = true;
	}

	Help("The game always asks for 60 Hz and one back buffer, without checking your monitor. Turn "
		"this off to keep exactly what the game asks for.");

	const std::vector<UINT>& rates = RefreshRates();

	char preview[64] = {};
	if (g_modVals.fullscreenRefreshHz == 0)
		sprintf_s(preview, "Automatic (keep the desktop's mode)");
	else
		sprintf_s(preview, "%d Hz", g_modVals.fullscreenRefreshHz);

	ImGui::BeginDisabled(!g_modVals.displayTuning);

	ImGui::BeginDisabled(!g_modVals.displaySync);

	if (ImGui::Checkbox(TrLabel("No tearing in exclusive fullscreen"), &g_modVals.displaySyncVsync))
	{
		SaveVideo("DisplaySyncVsync", g_modVals.displaySyncVsync ? 1 : 0);
		changed = true;
	}

	ImGui::EndDisabled();

	Help("Turns vsync on for you, even with UNI2's vsync off, so no line splits the picture. "
		"Costs at most the frame lead in input lag. Needs \"Line frames up with the screen\" on. "
		"Applies after an alt-tab or a restart. Default: on.");

	Ui::SetItemWidth(320.0f);

	if (ImGui::BeginCombo(TrLabel("Fullscreen refresh"), preview))
	{
		if (ImGui::Selectable(TrLabel("Automatic (keep the desktop's mode)"),
			g_modVals.fullscreenRefreshHz == 0))
		{
			g_modVals.fullscreenRefreshHz = 0;
			SaveVideo("FullscreenRefreshHz", 0);
			changed = true;
		}

		for (const UINT rate : rates)
		{
			char label[32] = {};
			sprintf_s(label, "%u Hz%s", rate, rate % 60 == 0 ? " (divides by 60)" : "");

			if (ImGui::Selectable(label, g_modVals.fullscreenRefreshHz == static_cast<int>(rate)))
			{
				g_modVals.fullscreenRefreshHz = static_cast<int>(rate);
				SaveVideo("FullscreenRefreshHz", g_modVals.fullscreenRefreshHz);
				changed = true;
			}
		}

		ImGui::EndCombo();
	}

	Help("With the game's vsync off, the refresh rate only changes how fast a frame reaches the "
		"screen. Keeping the desktop's mode is the fastest and the easiest to alt-tab out of.\n\n"
		"With vsync on, a rate that does not divide by 60 stutters. Automatic then picks the "
		"highest rate that does.\n\n"
		"Restart the game to apply.");

	ImGui::BeginDisabled(!vsync);

	if (ImGui::Checkbox(TrLabel("Use a second back buffer"), &g_modVals.extraBackBuffer))
	{
		SaveVideo("ExtraBackBuffer", g_modVals.extraBackBuffer ? 1 : 0);
		changed = true;
	}

	Help("With vsync on, a late frame can wait here instead of costing a whole refresh. It adds up "
		"to a frame of input lag.\n\n"
		"With vsync off it only adds a frame of delay, so leave it off.");

	ImGui::EndDisabled();

	if (!vsync)
	{
		ImGui::Indent();
		Muted("Greyed out because the game's vsync is off, and a second buffer would only add lag. "
			"Turn on vsync in the game's Video menu to use it.");
		ImGui::Unindent();
	}

	ImGui::EndDisabled();
	ImGui::EndDisabled();

	if (windowed)
	{
		Muted("Greyed out because the game is windowed. A window cannot set the refresh rate, "
			"and Windows already holds a frame itself.");
	}

	return changed;
}

bool PerformanceWindow::DrawAdvanced()
{
	if (!ImGui::CollapsingHeader(TrLabel("Advanced")))
		return false;

	bool changed = false;

	if (ImGui::Checkbox(TrLabel("Wake the input thread for every message"),
		&g_modVals.pumpWaitAllInput))
	{
		SaveVideo("PumpWaitAllInput", g_modVals.pumpWaitAllInput ? 1 : 0);
		changed = true;
	}

	Help("The input thread normally handles one message per millisecond. This handles them as fast "
		"as they come, so the window and overlay respond faster, but moving the mouse uses more "
		"CPU. Needs \"Wake the input thread right away\" on.");

	ImGui::BeginDisabled(!g_modVals.displaySync);

	changed = MillisecondsSlider("Frame lead", "DisplaySyncLeadMs", &g_modVals.displaySyncLeadMs,
		kDisplaySyncLeadMinMs, kDisplaySyncLeadMaxMs) || changed;

	Help("How early a frame is ready before the screen refreshes. Lower means less input lag; raise it "
		"if motion still stutters. Default: 8 ms. Needs \"Line frames up with the screen\" on.");

	changed = MillisecondsSlider("Read input later", "DisplaySyncDelayBiasMs", &g_modVals.displaySyncDelayBiasMs,
		kDisplaySyncBiasMinMs, kDisplaySyncBiasMaxMs) || changed;

	Help("Waits after each frame before the game reads your buttons, so they are read closer to when "
		"the next frame is shown. Less input lag. When the game needs the time the mod waits less, so "
		"no frame comes late. Default: 0 ms. Needs \"Line frames up with the screen\" on.");

	ImGui::EndDisabled();

	return changed;
}

bool PerformanceWindow::DrawPresets()
{
	ImGui::SeparatorText(Tr("Presets"));

	bool changed = false;

	if (ImGui::Button(TrLabel("Recommended")))
	{
		ApplyPreset(true, true, true);
		changed = true;
	}

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Every option above on, the desktop's display mode and one back buffer. "
			"None of it keeps a CPU core busy."));
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Game defaults")))
	{
		ApplyPreset(false, false, false);
		g_modVals.displayTuning = false;
		SaveVideo("DisplayTuning", 0);
		changed = true;
	}

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip(Tr("Everything off. Use this to measure against."));

	return changed;
}

void PerformanceWindow::DrawPerformanceTab()
{
	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Right now"));
	DrawWhatIsHappening();

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Options"));

	bool changed = DrawOptions();

	ImGui::Spacing();
	changed = DrawDisplayGroup() || changed;

	ImGui::Spacing();
	changed = DrawAdvanced() || changed;

	ImGui::Spacing();
	changed = DrawPresets() || changed;

	ImGui::Spacing();
	DrawDiagnostics();

	if (!changed)
		return;

	ProcessTuning::Apply();
	PumpWait::Apply();
	if (!g_modVals.renderTargetPool)
		RenderTargetPool::Flush();
	Profiler::Reset();
}

void PerformanceWindow::DrawMetricsTab()
{
	bool measuring = Profiler::IsEnabled();

	if (ImGui::Checkbox(TrLabel("Measure"), &measuring))
	{
		g_modVals.profilerEnabled = measuring;
		Profiler::SetEnabled(measuring);
		Settings::SaveInt("Debug", "Profiler", measuring ? 1 : 0);
	}

	Help("Times each frame, how long Present waits, and every step of the mod's work. Off by "
		"default, so it costs nothing when you are not measuring.");

	if (!measuring)
	{
		ImGui::Spacing();
		Muted("Nothing is being measured. Turn on Measure and play for a few seconds.");
		return;
	}

	ImGui::Spacing();

	const bool hasBaseline = Profiler::HasBaseline();


	static DWORD metricsTick = 0;
	static double metricsFps = 0.0;
	static Profiler::Stats framePresent = {};
	static Profiler::Stats frameBaseline = {};
	static Profiler::Stats blockStats = {};
	static Profiler::Stats tickStats = {};
	static Profiler::Stats tickBaseline = {};

	if (ShouldRefresh(metricsTick))
	{
		metricsFps = Profiler::GetPresentedFps();
		framePresent = Profiler::GetPresentStats();
		frameBaseline = Profiler::GetBaselinePresentStats();
		blockStats = Profiler::GetPresentBlockStats();
		tickStats = Profiler::GetTickStats();
		tickBaseline = Profiler::GetBaselineTickStats();
	}

	ImGui::Text(Tr("Presenting %.1f frames a second"), metricsFps);

	{
		const D3DPRESENT_PARAMETERS& setup = DeviceHooks::GetPresentParameters();

		ImGui::Text(Tr("Swap effect %s, %s, %s, %u back buffer%s, %s"),
			SwapEffectName(setup.SwapEffect), setup.Windowed ? "windowed" : "exclusive fullscreen",
			VsyncLabel(setup), setup.BackBufferCount,
			setup.BackBufferCount == 1 ? "" : "s",
			GraphicsWrapper::IsPresent() ? GraphicsWrapper::Name() : "native Direct3D 9");

		const char* const dxvkPresentMode = Dxvk::IsRunning() ? Dxvk::LastPresentMode() : nullptr;

		if (dxvkPresentMode != nullptr)
			ImGui::Text(Tr("DXVK's real present mode: %s"), dxvkPresentMode);
	}

	ImGui::Spacing();

	DrawIntervalTable("Frame interval", framePresent, frameBaseline, hasBaseline, true);

	Muted("The time between two finished frames, which is what smoothness means. Median is the "
		"typical frame. Spread and distance from target show judder. Frames over 20 ms are "
		"dropped frames.");

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Frame interval, close up"));
	DrawFineHistogram();

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Frame interval, whole range"));
	DrawHistogram();

	ImGui::Spacing();

	DrawIntervalTable("Present", blockStats, Profiler::Stats(), false, false);

	Muted("How long it takes to hand the frame to the driver. With vsync on this is the wait for "
		"the monitor, and two clusters here mean the refresh rate does not divide by 60.");

	ImGui::Spacing();

	DrawIntervalTable("Battle tick", tickStats, tickBaseline, hasBaseline, false);

	Muted("The time between two game logic steps. Only counts during a match, and reads zero "
		"while frame stepping pauses the game.");

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Input lag"));

	const float lastLag = InputLagMeter::GetLastMs();
	const float averageLag = InputLagMeter::GetAverageMs();
	const int trusted = InputLagMeter::GetTrustedCount();

	if (averageLag > 0.0f)
	{
		ImGui::Text(Tr("%.1f ms average over %d trusted samples (%.1f frames), last %.1f ms"),
			averageLag, trusted, averageLag / (1000.0f / 60.0f), lastLag);
	}
	else
	{
		ImGui::TextDisabled(Tr("Open Player Control and press something to measure."));
	}

	Muted("Measured from a button press to the character reading it, which is the part of the delay "
		"the game can see. Direct3D 9 cannot report the display part, so the number below is an "
		"estimate.");

	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();
	const double refresh = present.FullScreen_RefreshRateInHz != 0
		? 1000.0 / present.FullScreen_RefreshRateInHz : 1000.0 / 60.0;

	ImGui::Text(Tr("Display side, estimated: %.1f ms"), blockStats.medianMs +
		present.BackBufferCount * refresh);

	ImGui::Spacing();
	DrawSections(hasBaseline);

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Before and after"));

	Muted("Turn Measure on. Go to training mode, same character, same corner. Play thirty seconds. "
		"Press Capture baseline. Change one thing on the Performance tab. Play the same thirty "
		"seconds. Read the Change column, then Copy summary and paste it into the bug report.");

	if (hasBaseline)
		ImGui::Text(Tr("Baseline: %s"), Profiler::GetBaselineLabel());
	else
		ImGui::TextDisabled(Tr("No baseline captured yet."));

	ImGui::Text(Tr("Live sample: %d frames"), Profiler::GetSampleCount());

	if (ImGui::Button(TrLabel("Capture baseline")))
	{
		char label[192] = {};
		BuildBaselineLabel(label, sizeof(label));
		Profiler::CaptureBaseline(label);
		Profiler::Reset();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Clear baseline")))
		Profiler::ClearBaseline();

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Reset live")))
		Profiler::Reset();

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Copy summary")))
	{
		char summary[2048] = {};
		Profiler::BuildSummary(summary, sizeof(summary));
		ImGui::SetClipboardText(summary);
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Export CSV")))
	{
		const std::string path = GetModLogPath("performance.csv");
		Profiler::ExportCsv(path.c_str());
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Write to log")))
		Profiler::DumpToLog();
}

void PerformanceWindow::DrawPotatoTab()
{
	ImGui::Spacing();

	Muted("These levels only change how the frame is drawn. They do not change gameplay, your "
		"opponent never sees them, and the stage is still drawn at every level.");

	ImGui::Spacing();

	bool changed = false;
	const int level = PotatoMode::GetLevel();

	for (int candidate = 0; candidate < PotatoMode::Level_COUNT; ++candidate)
	{
		if (ImGui::RadioButton(PotatoMode::GetLevelName(candidate), level == candidate) &&
			candidate != level)
		{
			PotatoMode::Apply(candidate);
			changed = true;
		}

		ImGui::Indent();
		Muted("%s", PotatoMode::Describe(candidate));

		if (candidate == PotatoMode::Level_Potato && level == PotatoMode::Level_Potato)
			changed = DrawPotatoHeight() || changed;

		ImGui::Unindent();
	}

	ImGui::Spacing();

	Muted("To apply the drawing size, restart the game or change any option in its Video menu. "
		"Everything else applies right away. In exclusive fullscreen the size is rounded up to a "
		"mode your monitor has, so a 4:3 mode will letterbox or stretch.");

	changed = DrawStageResolution() || changed;

	ImGui::Spacing();

	if (ImGui::Checkbox(TrLabel("Draw the empty stage"), &g_modVals.simpleStage))
	{
		StageColor::SetColor(0x000000u);
		StageColor::SetEnabled(g_modVals.simpleStage);
		Settings::SaveInt("Graphics", "SimpleStage", g_modVals.simpleStage ? 1 : 0);
		Settings::SaveInt("Video", "FlatStage", StageColor::IsEnabled() ? 1 : 0);
		Settings::SaveInt("Video", "FlatStageColour", 0);
		changed = true;
	}

	ImGui::Indent();
	Muted("Not part of any level above, because a match with no background is worse than a blurry "
		"one. Use it if your PC still cannot hold 60 fps on Potato.");
	ImGui::Unindent();

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Active now"));

	DrawPotatoState();

	if (!changed)
		return;

	PumpWait::Apply();
	EngineQuality::Apply();
	Profiler::Reset();
}

void PerformanceWindow::DrawImprovementsTab()
{
	ImGui::Spacing();

	bool changed = GraphicsPanel::DrawEverythingOff();

	ImGui::SameLine();
	Muted("The opposite of POTATO MODE: the game is drawn bigger than 720p.");

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Output resolution"));

	const int level = Improvements::GetLevel();

	for (int candidate = 0; candidate < Improvements::Level_COUNT; ++candidate)
	{
		if (candidate > 0)
			ImGui::SameLine();

		if (ImGui::RadioButton(Improvements::GetLevelName(candidate), level == candidate) &&
			candidate != level)
		{
			Improvements::Apply(candidate);
			changed = true;
		}
	}

	Help("The size of the finished picture sent to your screen. Set it to your screen's resolution. "
		"The game's 720p picture is enlarged to it by the upscale filter below, and the "
		"stage follows the render resolution below. Needs a restart.");

	Muted("%s", Improvements::Describe(Improvements::GetLevel()));

	changed = DrawStageResolution() || changed;

	GraphicsPanel::DrawPictureQuality();

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Active now"));

	DrawPotatoState();
	GraphicsPanel::DrawPostStatus();

	if (!changed)
		return;

	Profiler::Reset();
}

bool PerformanceWindow::DrawStageResolution()
{
	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Stage resolution"));

	const int level = StageResolution::GetLevel();
	bool changed = false;

	for (int candidate = 0; candidate < StageSteps::kCount; ++candidate)
	{
		if (candidate > 0)
			ImGui::SameLine();

		ImGui::PushID(candidate);

		if (ImGui::RadioButton(StageResolution::GetLevelName(candidate), level == candidate) && candidate != level)
		{
			StageResolution::Apply(candidate);
			changed = true;
		}

		ImGui::PopID();
	}

	Help("The size the 3D stage is drawn at. Lower is lighter, higher is sharper. Match the output "
		"resolution. Game default: 720p. Needs a restart.");

	bool wholeScene = SceneLayer::GetLevel() == SceneLayer::Level_RenderResolution;

	if (ImGui::Checkbox(TrLabel("Characters and text filters"), &wholeScene))
	{
		SceneLayer::Apply(wholeScene ? SceneLayer::Level_RenderResolution : SceneLayer::Level_Native);
		changed = true;
	}

	Help("Draws characters, effects, menus and text at the stage resolution instead of 720p. Only above "
		"720p. Game default: off. Needs a restart.");

	if (wholeScene)
		DrawSceneLooks();

	DrawScaledTargetsState();
	return changed;
}

void PerformanceWindow::DrawScaledTargetsState()
{
	if (ScaledTargets::NeedsRestart())
		Warn("Restart the game to apply.");
	else
		ImGui::Text(Tr("Now: %s"), ScaledTargets::GetStatusText());
}

void PerformanceWindow::DrawDiagnostics()
{
	ImGui::SeparatorText(Tr("Diagnostics"));

	Muted("MMCSS Games: %s", ProcessTuning::IsGameThreadBoosted() ? "active" : "off");
	Muted("Sound status cache: %s", SoundStatusCache::StatusText());
	Muted("Async sprite free: %s", AsyncCgFree::StatusText());
	Muted("Render target pool: %s", RenderTargetPool::StatusText());
	Muted("Menu frame rate: %s", MenuFrameRate::StatusText());

	ImGui::Spacing();

	if (ImGui::Button(TrLabel("Log camera diagnostic now")))
		Camera::LogDiagnostic();

	Help("Writes a snapshot of the next frame to the log: render sizes, the picture the game is "
		"drawing inside the window, the camera matrices, each player's position and every draw "
		"call. Press it when something looks out of place, then send the newest file in "
		"UNI2-IM\\Logs.");
}

bool PerformanceWindow::DrawPotatoHeight()
{
	ImGui::Spacing();

	const int current = PotatoMode::GetHeight();
	bool changed = false;

	for (const int height : PotatoMode::kHeights)
	{
		int width = 0;
		int rounded = 0;
		PotatoMode::SizeForHeight(height, width, rounded);

		char label[48] = {};
		snprintf(label, sizeof(label), "%dp (%dx%d)", height, width, rounded);

		if (ImGui::RadioButton(label, current == height) && current != height)
		{
			PotatoMode::SetHeight(height);
			changed = true;
		}

		ImGui::SameLine();
	}

	ImGui::NewLine();
	return changed;
}

void PerformanceWindow::DrawPotatoState()
{
	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();

	if (g_modVals.presentWidth > 0 && g_modVals.presentHeight > 0)
	{
		const unsigned askedWidth = static_cast<unsigned>(g_modVals.presentWidth);
		const unsigned askedHeight = static_cast<unsigned>(g_modVals.presentHeight);

		const bool exact = present.BackBufferWidth == askedWidth &&
			present.BackBufferHeight == askedHeight;

		const bool rounded = !present.Windowed && !exact &&
			present.BackBufferWidth >= askedWidth && present.BackBufferHeight >= askedHeight;

		if (exact)
		{
			ImGui::TextColored(kGoodColour, Tr("Drawing at %ux%u and %s it to the window"),
				present.BackBufferWidth, present.BackBufferHeight,
				DeviceHooks::GetOverlayScale() > 1.0f ? "fitting" : "stretching");
		}
		else if (rounded)
		{
			ImGui::TextColored(kGoodColour, Tr("Drawing at %ux%u, the smallest mode your monitor "
				"has that fits the %dx%d you asked for"), present.BackBufferWidth,
				present.BackBufferHeight, g_modVals.presentWidth, g_modVals.presentHeight);
		}
		else
		{
			Warn("Asked to draw at %dx%d, still drawing at %ux%u. Restart the game, or change "
				"any option in its Video menu.",
				g_modVals.presentWidth, g_modVals.presentHeight, present.BackBufferWidth,
				present.BackBufferHeight);
		}
	}
	else
	{
		ImGui::Text(Tr("Drawing at %ux%u, set by the game's Display option"),
			present.BackBufferWidth, present.BackBufferHeight);
	}

	if (!present.Windowed)
	{
		Muted("Exclusive fullscreen: your monitor switches to this mode instead of stretching the "
			"picture in a window.");
	}

	ImGui::Text(Tr("Back buffer multisampling %s"),
		present.MultiSampleType == D3DMULTISAMPLE_NONE ? "off" : "on");

	bool filterOn = false;
	if (EngineQuality::ReadCharacterFilter(filterOn))
	{
		ImGui::Text(Tr("Character Visual Improvements is %s"), filterOn ? "on" : "off");

		if (filterOn && !EngineQuality::WantsCharacterFilter())
			Warn("It should be off. %s", EngineQuality::GetStatusText());
	}
}
