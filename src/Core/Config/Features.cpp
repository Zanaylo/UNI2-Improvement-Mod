#include "Core/Config/Features.h"

#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/info.h"

namespace {

constexpr char kSection[] = "Modules";

bool g_frozen = false;
bool g_frozenStreamer = false;
bool g_loaded[FeatureCatalog::Id_COUNT] = {};

bool SuppressedByStreamer(FeatureCatalog::Id id)
{
	switch (id)
	{
	case FeatureCatalog::Id_Music:
	case FeatureCatalog::Id_Subtitles:
	case FeatureCatalog::Id_Palettes:
	case FeatureCatalog::Id_Stages:
	case FeatureCatalog::Id_VoicesAndSound:
	case FeatureCatalog::Id_GamePatches:
	case FeatureCatalog::Id_CharacterArt:
	case FeatureCatalog::Id_ModPacks:
		return true;
	default:
		return false;
	}
}

bool* Flag(FeatureCatalog::Id id)
{
	static bool* const flags[FeatureCatalog::Id_COUNT] = {
		&g_modVals.moduleMusic,
		&g_modVals.moduleSubtitles,
		&g_modVals.modulePrivacy,
		&g_modVals.moduleNetcodePatches,
		&g_modVals.moduleNetplayWindow,
		&g_modVals.moduleTraining,
		&g_modVals.modulePalettes,
		&g_modVals.moduleStages,
		&g_modVals.moduleReplays,
		&g_modVals.moduleVoicesAndSound,
		&g_modVals.moduleGamePatches,
		&g_modVals.moduleCharacterArt,
		&g_modVals.moduleModPacks,
		&g_modVals.moduleGraphics,
	};

	if (id < 0 || id >= FeatureCatalog::Id_COUNT)
		return nullptr;

	return flags[id];
}

}

void Features::Freeze()
{
	if (g_frozen)
		return;

	g_frozenStreamer = g_modVals.streamerMode;

	for (int id = 0; id < FeatureCatalog::Id_COUNT; ++id)
	{
		const auto feature = static_cast<FeatureCatalog::Id>(id);
		g_loaded[id] = IsOn(feature) && !(g_frozenStreamer && SuppressedByStreamer(feature));
	}

	g_frozen = true;
}

void Features::EnableTransient(FeatureCatalog::Id id)
{
	bool* const flag = Flag(id);

	if (flag != nullptr)
		*flag = true;
}

bool Features::IsAvailable(FeatureCatalog::Id id)
{
	return id >= 0 && id < FeatureCatalog::Id_COUNT;
}

bool Features::IsOn(FeatureCatalog::Id id)
{
	if (!IsAvailable(id))
		return false;

	const bool* const flag = Flag(id);
	return flag != nullptr && *flag;
}

bool Features::IsLoaded(FeatureCatalog::Id id)
{
	if (!IsAvailable(id))
		return false;

	if (!g_frozen)
		return IsOn(id);

	return g_loaded[id];
}

bool Features::Shows(FeatureCatalog::Id id)
{
	return IsOn(id) && IsLoaded(id);
}

bool Features::IsStreamerModeFrozen()
{
	return g_frozen ? g_frozenStreamer : g_modVals.streamerMode;
}

void Features::Set(FeatureCatalog::Id id, bool on)
{
	bool* const flag = Flag(id);

	if (flag == nullptr)
		return;

	*flag = on;
	Settings::SaveInt(kSection, FeatureCatalog::Get(id).key, on ? 1 : 0);
}

bool Features::NeedsRestart()
{
	if (g_frozen && g_modVals.streamerMode != g_frozenStreamer)
		return true;

	for (int id = 0; id < FeatureCatalog::Id_COUNT; ++id)
	{
		const auto feature = static_cast<FeatureCatalog::Id>(id);
		const bool wanted = IsOn(feature) && !(g_modVals.streamerMode && SuppressedByStreamer(feature));

		if (wanted != IsLoaded(feature))
			return true;
	}

	return false;
}
