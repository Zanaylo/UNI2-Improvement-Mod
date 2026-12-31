#include "Core/Boot/Modules.h"

#include "Addons/AddonManager.h"
#include "Game/Lobby/RoomAutomation.h"

#include "Core/Config/Features.h"
#include "Core/Config/interfaces.h"
#include "Core/Harness/CleanFrame.h"
#include "Core/Harness/FrameGrab.h"
#include "Core/Harness/InjectedKeys.h"
#include "Core/Input/BackgroundKeyboard.h"
#include "Core/Profiler.h"
#include "Core/SpikeWatch.h"
#include "Core/FramePhases.h"
#include "Core/Input/WindowsPointer.h"
#include "Core/Boot/ProcessTuning.h"
#include "Core/StallSampler.h"
#include "Game/Audio/SoundHolderGuard.h"
#include "Game/Audio/SoundStatusCache.h"
#include "Game/Audio/SoundVolumeBackground.h"
#include "Game/Engine/AsyncCgFree.h"
#include "Core/logger.h"
#include "D3D9/Device/DeviceCensus.h"
#include "D3D9/Device/SceneScale.h"
#include "D3D9/Post/SceneUpscale.h"
#include "D3D9/Device/StageDetail.h"
#include "D3D9/Batch2D/BatchProbe.h"
#include "D3D9/Stage3D/StageProbe.h"
#include "D3D9/Stage3D/StageReplay.h"
#include "D3D9/Batch2D/BatchReplay.h"
#include "D3D9/Present12/FramePrediction.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Device/ReleasedTargetGuard.h"
#include "D3D9/FrameList/FrameListProbe.h"
#include "D3D9/FrameList/FrameListView.h"
#include "Game/Audio/OldSoundNumbers.h"
#include "Game/Audio/AnnouncerImport.h"
#include "Game/Audio/BgmControl.h"
#include "Game/Audio/CharaSounds.h"
#include "Game/Audio/MusicRefresh.h"
#include "Game/Audio/OstImport.h"
#include "Game/Audio/SoundPacks.h"
#include "Game/Audio/SoundpackTransfer.h"
#include "Game/Audio/UserMusic.h"
#include "Game/Audio/VoiceImport.h"
#include "Game/Audio/WinVoiceWatch.h"
#include "Game/Battle/BossStatus.h"
#include "Game/Battle/CharaTint.h"
#include "Game/Battle/GameRestart.h"
#include "Game/Battle/KeyboardSeat.h"
#include "Game/Battle/ScreenShake.h"
#include "Game/Display/DisplaySync.h"
#include "Game/Display/HudOpacity.h"
#include "Game/Display/InputHistoryView.h"
#include "Game/Display/PotatoMode.h"
#include "Game/Display/PumpWait.h"
#include "Game/Engine/Camera.h"
#include "Game/Engine/CharaTracker.h"
#include "Game/Engine/HitboxData.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/SceneWatch.h"
#include "Game/Customize/AnnouncerKeep.h"
#include "Game/Customize/PortraitCompose.h"
#include "Game/Customize/PortraitDownload.h"
#include "Game/Files/DataSearchPath.h"
#include "Game/Files/ModFiles.h"
#include "Game/Lobby/IrHider.h"
#include "Game/Lobby/NameCensor.h"
#include "Game/Lobby/PersonaNameHook.h"
#include "Game/Lobby/RoomNameCensor.h"
#include "Game/Lobby/RoomHeaderGuard.h"
#include "Game/Characters/CharacterLock.h"
#include "Game/Lobby/CharaSwitch.h"
#include "Game/Lobby/RematchFighters.h"
#include "Game/Lobby/RoomMemberRecord.h"
#include "Game/Menus/BattleCockpit.h"
#include "Game/Menus/CharaSelectProbe.h"
#include "Game/Menus/ColourPicker.h"
#include "Game/Menus/ColourPreview.h"
#include "Game/Menus/ColourWindow.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Patches/PatchPacks.h"
#include "Game/Replays/ReplayFiles.h"
#include "Game/Replays/ReplayRescue.h"
#include "Game/Replays/ReplayState.h"
#include "Game/Stages/BgClear.h"
#include "Game/Stages/BgGrade.h"
#include "Game/Stages/BgMipmaps.h"
#include "Game/Stages/ExtraStages.h"
#include "Game/Stages/OnlineStage.h"
#include "Game/Stages/RandomStage.h"
#include "Game/Stages/StageCards.h"
#include "Game/Stages/StageImport.h"
#include "Game/Stages/StageCapture.h"
#include "Game/Stages/StageObjects.h"
#include "Game/Stages/StageKick.h"
#include "Game/Stages/StageSampler.h"
#include "Game/Customize/AnnouncerScroll.h"
#include "Game/Stages/StagePlacement.h"
#include "Game/Stages/TextureLoad.h"
#include "Game/Subtitles/SubtitleText.h"
#include "Game/Subtitles/SubtitleWatch.h"
#include "Hooks/InputProbe.h"
#include "Network/BackgroundUpload.h"
#include "Network/MatchConnectSpeed.h"
#include "Network/RoomSearchDedup.h"
#include "Network/StandbyRecovery.h"
#include "Network/ModChannel.h"
#include "Network/NetplayTick.h"
#include "Network/ReceiveGuard.h"
#include "Network/RoomDataGuard.h"
#include "Network/OnlineTrainingBattle.h"
#include "Network/OnlineTrainingPanels.h"
#include "Network/OnlineTrainingRoom.h"
#include "Core/Boot/BackgroundPriority.h"
#include "Game/Lobby/WatchInProgressItem.h"
#include "Network/PaletteShare.h"
#include "Network/RoundLog.h"
#include "Network/GameResults.h"
#include "Network/RoundTripSmoothing.h"
#include "Network/Steam/RichPresence.h"
#include "Network/SaveStatePatch.h"
#include "Network/TimeSyncPatch.h"
#include "Overlay/Hud/ChargeMeterHud.h"
#include "Overlay/Hud/FrameMeterHud.h"
#include "Overlay/Hud/GrdPopupHud.h"
#include "Overlay/Hud/BossPickHud.h"
#include "Overlay/Hud/HealthReadout.h"
#include "Overlay/Hud/CharaSwitchHud.h"
#include "Overlay/Hud/MatchLabelsHud.h"
#include "Game/Menus/BossPick.h"
#include "Game/Rulesets/EngineProfile.h"
#include "Game/Rulesets/RosterWarning.h"
#include "Overlay/Hud/PeerMenuHud.h"
#include "Overlay/Hud/ProrationHud.h"
#include "Overlay/Hud/ReloadMeterHud.h"
#include "Overlay/Native/DisplaySettingsItems.h"
#include "Overlay/Native/HudOpacityItems.h"
#include "Overlay/Native/OptionTitle.h"
#include "Overlay/Native/SaveStateMenuItems.h"
#include "Overlay/Native/TrainingMenuItems.h"
#include "Palette/EffectBuffer.h"
#include "Palette/EffectOwner.h"
#include "Palette/EffectPaint.h"
#include "Palette/PaletteBinder.h"
#include "Palette/PaletteChoice.h"
#include "Palette/PaletteControl.h"
#include "Palette/PaletteDrawProbe.h"
#include "Palette/PaletteIdentity.h"
#include "Palette/PaletteManager.h"
#include "Palette/PaletteMemory.h"
#include "Palette/PaletteOwnerProbe.h"
#include "Palette/PalettePaint.h"
#include "Palette/PaletteSeat.h"
#include "Palette/PaletteTexture.h"
#include "Screens/ScreenDirector.h"
#include "Training/CharacterDraw.h"
#include "Training/CutInDraw.h"
#include "Training/Dummy/PlayerControl.h"
#include "Training/FrameStepper.h"
#include "Training/QuickTraining.h"
#include "Training/SaveStates/TakeoverSaveStates.h"
#include "Training/SaveStates/TrainingSaveStates.h"
#include "Training/Setups/TrainingSetups.h"
#include "Training/StageColor.h"
#include "Training/TrainingSave.h"
#include "Training/TrainingVisibility.h"
#include "Web/UpdateInstall.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <type_traits>
#include <vector>

namespace {

constexpr DWORD kSlowStageMs = 50;
constexpr Profiler::Section kUntimed = Profiler::Section_COUNT;

using DeviceStep = void (*)(IDirect3DDevice9*);

struct Task
{
	template <typename Plain, std::enable_if_t<std::is_convertible<Plain, Modules::Step>::value, int> = 0>
	constexpr Task(Plain plain)
		: step(plain)
		, deviceStep(nullptr)
	{
	}

	template <typename WithDevice,
		std::enable_if_t<std::is_convertible<WithDevice, DeviceStep>::value, int> = 0>
	constexpr Task(WithDevice withDevice)
		: step(nullptr)
		, deviceStep(withDevice)
	{
	}

	void Run(IDirect3DDevice9* device) const
	{
		if (step != nullptr)
			step();
		else
			deviceStep(device);
	}

	Modules::Step step;
	DeviceStep deviceStep;
};

constexpr int kAlways = -1;

struct NamedStep
{
	const char* name;
	Modules::Step step;
	int feature = kAlways;
};

bool Loaded(int feature)
{
	return feature == kAlways || Features::IsLoaded(static_cast<FeatureCatalog::Id>(feature));
}

bool Wanted(const NamedStep& stage)
{
	return Loaded(stage.feature);
}

const NamedStep kGameHooks[] = {
	{ "game hooks: spike watch", [] { SpikeWatch::Install(); } },
	{ "game hooks: stall sampler", [] { if (g_modVals.stallSampler) StallSampler::Start(); } },
	{ "game hooks: frame phases", [] { FramePhases::Prepare(); } },
	{ "game hooks: windows pointer", [] { WindowsPointer::Install(); } },
	{ "game hooks: sound volume", [] { SoundVolumeBackground::Install(); } },
	{ "game hooks: sound status cache", [] { SoundStatusCache::Install(); } },
	{ "game hooks: sound holder guard", [] { SoundHolderGuard::Install(); } },
	{ "game hooks: async cg free", [] { AsyncCgFree::Install(); } },
	{ "game hooks: chara tracker", [] { CharaTracker::Install(); } },
	{ "game hooks: frame stepper", [] { FrameStepper::Initialize(); }, FeatureCatalog::Id_Training },
	{ "game hooks: character draw", [] { if (!Features::IsStreamerModeFrozen()) CharacterDraw::Install(); }, FeatureCatalog::Id_Training },
	{ "game hooks: cut-in draw", [] { if (!Features::IsStreamerModeFrozen()) CutInDraw::Install(); }, FeatureCatalog::Id_Training },
	{ "game hooks: player control", [] { PlayerControl::Initialize(); }, FeatureCatalog::Id_Training },
	{ "game hooks: palette memory", [] { if (g_modVals.showLegacyPalettes) PaletteMemory::Install(); }, FeatureCatalog::Id_Palettes },
	{ "game hooks: palette owner probe", [] { PaletteOwnerProbe::Install(); }, FeatureCatalog::Id_Palettes },
	{ "game hooks: effect paint", [] { EffectPaint::Install(); }, FeatureCatalog::Id_Palettes },
	{ "game hooks: palette draw probe", [] { if (g_modVals.showLegacyPalettes) PaletteDrawProbe::Install(); }, FeatureCatalog::Id_Palettes },
	{ "game hooks: keyboard seat", [] { KeyboardSeat::Initialize(); } },
	{ "game hooks: replay files", [] { ReplayFiles::Initialize(); }, FeatureCatalog::Id_Replays },
	{ "game hooks: replay rescue", [] { ReplayRescue::Initialize(); }, FeatureCatalog::Id_Replays },
	{ "game hooks: boss status", [] { BossStatus::Install(); BossPick::Install(); }, FeatureCatalog::Id_GamePatches },
	{ "game hooks: screen shake", [] { ScreenShake::Install(); } },
	{ "game hooks: training menu", [] { if (!Features::IsStreamerModeFrozen()) TrainingMenuItems::Install(); } },
	{ "game hooks: training save states", [] { if (!Features::IsStreamerModeFrozen() && TrainingSaveStates::Install()) SaveStateMenuItems::Install(); }, FeatureCatalog::Id_Training },
	{ "game hooks: takeover save states", [] { if (!Features::IsStreamerModeFrozen()) TakeoverSaveStates::Install(); }, FeatureCatalog::Id_Training },
	{ "game hooks: option menu", [] { if (!Features::IsStreamerModeFrozen()) DisplaySettingsItems::Install(); }, FeatureCatalog::Id_Graphics },
	{ "game hooks: hud opacity", [] { if (!Features::IsStreamerModeFrozen() && HudOpacity::Install()) HudOpacityItems::Install(); } },
	{ "game hooks: input history", [] { if (!Features::IsStreamerModeFrozen()) InputHistoryView::Install(); } },
	{ "game hooks: match labels", [] { if (!Features::IsStreamerModeFrozen()) MatchLabelsHud::Install(); } },
	{ "game hooks: training hud", [] { if (!Features::IsStreamerModeFrozen()) ProrationHud::Install(); }, FeatureCatalog::Id_Training },
	{ "game hooks: name censor", [] { NameCensor::Install(); }, FeatureCatalog::Id_Privacy },
	{ "game hooks: replay names", [] { PersonaNameHook::Install(); }, FeatureCatalog::Id_Replays },
	{ "game hooks: room name censor", [] { RoomNameCensor::Install(); }, FeatureCatalog::Id_Privacy },
	{ "game hooks: ir hider", [] { IrHider::Install(); }, FeatureCatalog::Id_Privacy },
	{ "game hooks: announcer keep", [] { AnnouncerKeep::Install(); }, FeatureCatalog::Id_CharacterArt },
	{ "game hooks: room header guard", [] { RoomHeaderGuard::Install(); } },
	{ "game hooks: room member record", [] { RoomMemberRecord::Install(); } },
	{ "game hooks: rematch fighters", [] { RematchFighters::Install(); }, FeatureCatalog::Id_GamePatches },
	{ "game hooks: character switch", [] { CharaSwitch::Install(); }, FeatureCatalog::Id_GamePatches },
	{ "game hooks: online stage", [] { OnlineStage::Install(); } },
	{ "game hooks: colour picker", [] { ColourPicker::Install(); }, FeatureCatalog::Id_Palettes },
	{ "game hooks: colour window", [] { ColourWindow::Install(); }, FeatureCatalog::Id_Palettes },
	{ "game hooks: random stage", [] { RandomStage::Install(); }, FeatureCatalog::Id_Stages },
	{ "game hooks: subtitle watch", [] { SubtitleWatch::Install(); }, FeatureCatalog::Id_Subtitles },
	{ "game hooks: old sound numbers", [] { OldSoundNumbers::Install(); }, FeatureCatalog::Id_GamePatches },
	{ "game hooks: subtitle text", [] { SubtitleText::Install(); }, FeatureCatalog::Id_Subtitles },
	{ "game hooks: stage objects", [] { StageObjects::Initialize(); }, FeatureCatalog::Id_Stages },
	{ "game hooks: stage sampler", [] { StageSampler::Initialize(); }, FeatureCatalog::Id_Stages },
	{ "game hooks: announcer scroll", [] { AnnouncerScroll::Initialize(); }, FeatureCatalog::Id_CharacterArt },
	{ "game hooks: released target guard", [] { ReleasedTargetGuard::Install(); } },
	{ "game hooks: texture load", [] { TextureLoad::Install(); } },
	{ "game hooks: stage cards", [] { StageCards::Initialize(); }, FeatureCatalog::Id_Stages },
	{ "game hooks: bgm control", [] { BgmControl::Initialize(); }, FeatureCatalog::Id_Music },
	{ "game hooks: pump wait", [] { PumpWait::Apply(); } },
	{ "game hooks: keyboard seat saved", [] { KeyboardSeat::ApplySaved(); } },
	{ "game hooks: save state pool", [] { SaveStatePatch::Install(); }, FeatureCatalog::Id_NetcodePatches },
	{ "game hooks: time sync", [] { TimeSyncPatch::Install(); }, FeatureCatalog::Id_NetcodePatches },
	{ "game hooks: round trip smoothing", [] { RoundTripSmoothing::Install(); }, FeatureCatalog::Id_NetcodePatches },
	{ "game hooks: receive guard", [] { ReceiveGuard::Install(); } },
	{ "game hooks: room data guard", [] { RoomDataGuard::Install(); } },
	{ "game hooks: match connect speed", [] { MatchConnectSpeed::Install(); } },
	{ "game hooks: room search dedup", [] { RoomSearchDedup::Install(); } },
	{ "game hooks: standby recovery", [] { StandbyRecovery::Install(); } },
	{ "game hooks: room automation", [] { RoomAutomation::Install(); } },
	{ "game hooks: online training room", [] { OnlineTrainingRoom::Install(); } },
	{ "game hooks: online training battle", [] { OnlineTrainingBattle::Install(); } },
	{ "game hooks: online training panels", [] { OnlineTrainingPanels::Install(); } },
};

const Task kPresentBegin[] = {
	[] { ProcessTuning::OnGameThread(); },
	[] { DisplaySync::OnFrame(); },
	[] { SceneWatch::OnFrame(); },
	[] { if (!ScreenDirector::kOnHold) CharaSelectProbe::OnFrame(); },
	[] { MemoryMap::InvalidateEffectSlotCache(); },
	[] { HitboxData::InvalidateFrameCache(); },
	[] { FrameListProbe::OnFrame(); },
	[] { BatchProbe::OnFrame(); },
	[] { StageProbe::OnFrame(); },
	[] { StageReplay::OnFrame(); },
	[] { BatchReplay::OnFrame(); },
	[] { FramePrediction::OnFrame(); },
	[] { if (!D3D9On12::PresentsItself()) D3D9On12::LogDebugMessages(); },
	[](IDirect3DDevice9* device) { StageCapture::OnPresent(device); },
};

const Task kFrame[] = {
	[] { NetplayTick::Update(); },
	[] { BackgroundPriority::Update(); },
	[] { if (!g_modVals.streamerMode && !Features::IsStreamerModeFrozen()) WatchInProgressItem::OnFrame(); },
	[] { RoundTripSmoothing::OnFrame(); },
	[] { RoundLog::OnFrame(); },
	[] { GameResults::OnFrame(); },
	[] { AddonManager::OnFrame(); },
	[] { RichPresence::OnFrame(); },
	[] { BackgroundUpload::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_GamePatches)) GamePatches::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_GamePatches)) CharacterLock::Update(); },
	[] { DataSearchPath::Assert(); },
	[] { ModFiles::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_GamePatches)) PatchPacks::OnFrame(); },
	[] { UpdateInstall::OnFrame(); },
	[] { EngineProfile::OnFrame(); },
	[] { RosterWarning::OnFrame(); },
	[] { GameRestart::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_Training)) FrameStepper::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Training)) TrainingSetups::Tick(); },
	[] { TrainingVisibility::Enforce(); },
	[] { if (Loaded(FeatureCatalog::Id_Music)) OstImport::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Stages)) StageImport::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Stages)) BgGrade::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Stages)) BgClear::Update(); },
	[](IDirect3DDevice9* device) { if (Loaded(FeatureCatalog::Id_Stages)) BgMipmaps::Assert(device); },
	[] { if (Loaded(FeatureCatalog::Id_Stages)) StagePlacement::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Stages)) StageKick::Update(); },
	[] { BattleCockpit::Update(); },
	[] { CharaTint::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Stages)) StageCards::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_VoicesAndSound)) { VoiceImport::Update(); } },
	[] { if (Loaded(FeatureCatalog::Id_CharacterArt)) { AnnouncerImport::Update(); } },
	[] { if (Loaded(FeatureCatalog::Id_CharacterArt)) { PortraitCompose::Update(); } },
	[] { if (Loaded(FeatureCatalog::Id_CharacterArt)) { PortraitDownload::Update(); } },
	[] { if (Loaded(FeatureCatalog::Id_VoicesAndSound)) SoundpackTransfer::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Music) && UserMusic::ConsumeChanged()) MusicRefresh::Reindex(); },
	[] { if (Loaded(FeatureCatalog::Id_VoicesAndSound)) { CharaSounds::Update(); } },
	[] { if (Loaded(FeatureCatalog::Id_Subtitles)) SubtitleWatch::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Music)) BgmControl::OnFrame(); },
	[] { TrainingSave::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_Training) && !Features::IsStreamerModeFrozen()) TrainingSaveStates::OnFrame(); },
	[] { if (!Features::IsStreamerModeFrozen()) TrainingMenuItems::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_Graphics) && !Features::IsStreamerModeFrozen()) { DisplaySettingsItems::OnFrame(); } },
	[] { if (!Features::IsStreamerModeFrozen()) HudOpacity::OnFrame(); },
	[] { if (!Features::IsStreamerModeFrozen()) InputHistoryView::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_VoicesAndSound)) { if (SoundPacks::ConsumeScanRequest()) SoundPacks::Scan(); } },
	[] { if (Loaded(FeatureCatalog::Id_VoicesAndSound)) { if (SoundPacks::ConsumeChanged()) ModFiles::Rescan(); } },
	[] { SoundVolumeBackground::OnFrame(); },
	[] { WinVoiceWatch::OnFrame(); },
	[] { DeviceCensus::OnFrame(); },
};

const Task kReplay[] = {
	[] { ReplayState::Update(); },
};

const Task kHud[] = {
	[](IDirect3DDevice9* device) { if (Loaded(FeatureCatalog::Id_Training)) { HudOpacity::Scope scope(HudLayers::Element_Mod); FrameMeterHud::Render(device); } },
	[](IDirect3DDevice9* device) { if (Loaded(FeatureCatalog::Id_Training)) { HudOpacity::Scope scope(HudLayers::Element_Mod); GrdPopupHud::Render(device); } },
	[](IDirect3DDevice9* device) { if (Loaded(FeatureCatalog::Id_Training)) { HudOpacity::Scope scope(HudLayers::Element_Mod); HealthReadout::Render(device); } },
	[](IDirect3DDevice9* device) { if (Loaded(FeatureCatalog::Id_Training)) { HudOpacity::Scope scope(HudLayers::Element_Mod); ChargeMeterHud::Render(device); } },
	[](IDirect3DDevice9* device) { if (Loaded(FeatureCatalog::Id_Training)) { HudOpacity::Scope scope(HudLayers::Element_Mod); ReloadMeterHud::Render(device); } },
	[](IDirect3DDevice9* device) { HudOpacity::Scope scope(HudLayers::Element_Menus); TrainingMenuItems::Render(device); },
	[](IDirect3DDevice9* device) { HudOpacity::Scope scope(HudLayers::Element_Menus); PeerMenuHud::Render(device); },
	[](IDirect3DDevice9* device) { if (Loaded(FeatureCatalog::Id_GamePatches)) { HudOpacity::Scope scope(HudLayers::Element_Menus); BossPickHud::Render(device); } },
	[](IDirect3DDevice9* device) { if (Loaded(FeatureCatalog::Id_GamePatches)) { HudOpacity::Scope scope(HudLayers::Element_Menus); CharaSwitchHud::Render(device); } },
	[](IDirect3DDevice9* device) { HudOpacity::Scope scope(HudLayers::Element_Battle); MatchLabelsHud::Render(device); },
	[](IDirect3DDevice9* device) { OptionTitle::Render(device); },
	[](IDirect3DDevice9* device) { FrameListView::Render(device); },
};

const Task kInput[] = {
	[] { BackgroundKeyboard::OnFrame(); },
	[] { InjectedKeys::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_Training)) PlayerControl::Update(); },
	[] { KeyboardSeat::Update(); },
	[] { if (Loaded(FeatureCatalog::Id_Replays)) { ReplayFiles::Update(); } },
};

void LegacyPalettes()
{
	if (!g_modVals.showLegacyPalettes)
		return;

	PaletteDrawProbe::OnFrame();
	PaletteBinder::OnFrame();
	PaletteIdentity::OnFrame();
	PaletteManager::OnFrame();
}

const Task kPalette[] = {
	[] { PaletteControl::OnFrame(); },
	[] { PaletteSeat::OnFrame(); },
	[] { PalettePaint::OnFrame(); },
	[] { ColourPreview::OnFrame(); },
	[] { EffectOwner::OnFrame(); },
	[] { EffectBuffer::OnFrame(); },
	[] { EffectPaint::OnFrame(); },
	[] { PaletteChoice::OnFrame(); },
	[] { PaletteTexture::OnFrame(); },
	&LegacyPalettes,
};

const Task kShare[] = {
	[] { ModChannel::Pump(); },
	[] { if (Loaded(FeatureCatalog::Id_Palettes)) PaletteShare::OnFrame(); },
};

const Task kTail[] = {
	[] { if (Loaded(FeatureCatalog::Id_Graphics)) SceneScale::OnFrame(); },
	[] { Camera::PollDiagnosticRequest(); },
	[] { if (Loaded(FeatureCatalog::Id_Graphics)) SceneUpscale::OnPresent(); },
	[] { if (Loaded(FeatureCatalog::Id_Graphics)) StageDetail::OnPresent(); },
	[] { InputProbe::OnFrame(); },
	[] { if (!g_modVals.streamerMode && !Features::IsStreamerModeFrozen()) StageColor::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_Training) && !g_modVals.streamerMode && !Features::IsStreamerModeFrozen()) QuickTraining::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_Stages)) ExtraStages::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_Stages)) OnlineStage::OnFrame(); },
	[] { if (Loaded(FeatureCatalog::Id_Graphics)) PotatoMode::OnFrame(); },
	[](IDirect3DDevice9* device) { FrameGrab::OnPresent(device); },
};

struct GroupTable
{
	Profiler::Section section;
	const Task* tasks;
	int count;
	int feature;
};

template <int N>
constexpr GroupTable Table(Profiler::Section section, const Task (&tasks)[N], int feature = kAlways)
{
	return { section, tasks, N, feature };
}

const GroupTable kGroups[Modules::Group_COUNT] = {
	Table(kUntimed, kPresentBegin),
	Table(Profiler::Section_PresentOnline, kFrame),
	Table(Profiler::Section_PresentReplay, kReplay),
	Table(Profiler::Section_PresentMeterHud, kHud),
	Table(kUntimed, kInput),
	Table(Profiler::Section_PresentPalette, kPalette, FeatureCatalog::Id_Palettes),
	Table(Profiler::Section_PresentShare, kShare),
	Table(kUntimed, kTail),
};

constexpr int kMostTasks = 40;
constexpr const char* kGroupNames[Modules::Group_COUNT] = {
	"begin", "frame", "replay", "hud", "input", "palette", "share", "tail",
};

struct TaskTime
{
	int64_t total;
	int64_t most;
	int calls;
};

TaskTime g_taskTimes[Modules::Group_COUNT][kMostTasks] = {};

void Accumulate(Modules::Group group, int index, int64_t spent)
{
	if (!Profiler::IsEnabled() || index >= kMostTasks)
		return;

	TaskTime& time = g_taskTimes[group][index];
	time.total += spent;
	time.most = spent > time.most ? spent : time.most;
	++time.calls;
}

void RunTasks(Modules::Group group, IDirect3DDevice9* device)
{
	const GroupTable& table = kGroups[group];
	const bool timed = Profiler::IsEnabled() || SpikeWatch::IsActive();

	if (!timed)
	{
		for (int i = 0; i < table.count; ++i)
			table.tasks[i].Run(device);

		return;
	}

	for (int i = 0; i < table.count; ++i)
	{
		const int64_t began = Profiler::Now();
		table.tasks[i].Run(device);
		const int64_t spent = Profiler::Now() - began;

		SpikeWatch::NoteTask(kGroupNames[group], i, spent);
		Accumulate(group, i, spent);
	}
}

std::atomic<const char*> g_runningStage{ nullptr };

int LogStageFault(const char* name, DWORD code)
{
	LOG("STAGE '%s' faulted (0x%08lx). Continuing without it - everything after this line was still "
		"installed.", name, static_cast<unsigned long>(code));

	return EXCEPTION_EXECUTE_HANDLER;
}

void RunProtected(const char* name, Modules::Step step)
{
	__try
	{
		step();
	}
	__except (LogStageFault(name, GetExceptionCode()))
	{
	}
}

}

void Modules::RunGuarded(const char* name, Step step)
{
	const DWORD started = GetTickCount();

	g_runningStage.store(name);
	RunProtected(name, step);
	g_runningStage.store(nullptr);

	const DWORD elapsed = GetTickCount() - started;

	if (elapsed >= kSlowStageMs)
		LOG("stage '%s' took %lu ms", name, static_cast<unsigned long>(elapsed));
}

const char* Modules::RunningStage()
{
	return g_runningStage.load();
}

bool Modules::InstallGameHooks()
{
	static bool ready = false;

	RunGuarded("game hooks: memory map", [] { ready = MemoryMap::Initialize(); });

	if (!ready)
		return false;

	Features::Freeze();

	for (const NamedStep& stage : kGameHooks)
	{
		if (!Wanted(stage))
		{
			LOG("%s: off in Config > Modules", stage.name);
			continue;
		}

		RunGuarded(stage.name, stage.step);
	}

	return true;
}

void Modules::Run(Group group, IDirect3DDevice9* device)
{
	if (group == Group_Hud && (CleanFrame::IsOn() || g_modVals.streamerMode))
		return;

	if (!Loaded(kGroups[group].feature))
		return;

	if (kGroups[group].section == kUntimed)
	{
		RunTasks(group, device);
		return;
	}

	Profiler::Scope scope(kGroups[group].section);
	RunTasks(group, device);
}

void Modules::ResetTaskTimes()
{
	for (TaskTime (&group)[kMostTasks] : g_taskTimes)
	{
		for (TaskTime& time : group)
			time = {};
	}
}

std::string Modules::SlowestTasks(int count)
{
	std::vector<std::pair<int64_t, std::string> > rows;

	for (int g = 0; g < Group_COUNT; ++g)
	{
		for (int i = 0; i < kMostTasks; ++i)
		{
			const TaskTime& time = g_taskTimes[g][i];

			if (time.calls == 0)
				continue;

			char row[96] = {};
			sprintf_s(row, "%s#%d max %.2fms avg %.3fms", kGroupNames[g], i, Profiler::ToMs(time.most),
				Profiler::ToMs(time.total) / time.calls);
			rows.push_back(std::make_pair(time.most, row));
		}
	}

	std::sort(rows.begin(), rows.end(),
		[](const std::pair<int64_t, std::string>& one, const std::pair<int64_t, std::string>& other)
	{
		return one.first > other.first;
	});

	std::string out;

	for (int i = 0; i < count && i < static_cast<int>(rows.size()); ++i)
		out += "|" + rows[i].second;

	return out;
}
