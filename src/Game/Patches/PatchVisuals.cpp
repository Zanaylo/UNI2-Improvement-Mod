#include "Game/Patches/PatchVisuals.h"

#include <cstring>

namespace {

constexpr const char* kHudFolder = "grpdat\\cockpit\\";
constexpr const char* kEffectSuffix = ".pat";
constexpr const char* kUni2EffectSuffix = "_uni2.pat";
constexpr const char* kUni1EffectSuffix = "_uni1.pat";
constexpr const char* kUnfixedUni1EffectSuffix = "_uni1_unfixed.pat";
constexpr const char* kUnfixedArcadeName = "arcade-unfixed";
constexpr const char* kEffectFolder = "data\\";
constexpr const char* kModFolder = "uni2-im\\";

bool IsEffect(const std::string& key)
{
	const size_t length = strlen(kEffectSuffix);

	return key.size() > length && key.compare(key.size() - length, length, kEffectSuffix) == 0;
}

bool IsHud(const std::string& key)
{
	return key.compare(0, strlen(kHudFolder), kHudFolder) == 0;
}

std::string WithSuffix(const std::string& key, const char* suffix)
{
	return key.substr(0, key.size() - strlen(kEffectSuffix)) + suffix;
}

size_t FolderAt(const std::string& path, const char* folder)
{
	const size_t at = path.find(folder);

	return at == std::string::npos || at == 0 || path[at - 1] == '\\' ? at : std::string::npos;
}

}

bool PatchVisuals::Keeps(const std::string& key, const Choice& choice)
{
	if (IsHud(key))
		return choice.oldHud;

	return choice.oldEffects || !IsEffect(key);
}

std::string PatchVisuals::Replacement(const std::string& key, const Choice& choice)
{
	if (choice.oldEffects || !IsEffect(key) || IsHud(key))
		return std::string();

	return WithSuffix(key, kUni2EffectSuffix);
}

PatchVisuals::Uni1Source PatchVisuals::ParseUni1Source(const std::string& saved)
{
	if (saved == kUnfixedArcadeName)
		return { Ruleset::Arcade, true };

	const Ruleset version = Rulesets::Parse(saved.c_str());

	return version != Ruleset::Uni2 ? Uni1Source{ version, false } : Uni1Source();
}

std::string PatchVisuals::Uni1SourceName(const Uni1Source& source)
{
	return source.unfixed ? kUnfixedArcadeName : Rulesets::Name(source.version);
}

std::string PatchVisuals::GameKey(const std::string& path)
{
	if (path.find(kModFolder) != std::string::npos)
		return std::string();

	const size_t hud = FolderAt(path, kHudFolder);
	const size_t at = hud != std::string::npos ? hud : FolderAt(path, kEffectFolder);

	return at != std::string::npos ? path.substr(at) : std::string();
}

std::string PatchVisuals::Uni1Look(const std::string& key, const Choice& choice)
{
	if (IsHud(key))
		return choice.uni1Hud ? key : std::string();

	return choice.uni1Effects && IsEffect(key) ? WithSuffix(key, kUni1EffectSuffix) : std::string();
}

std::string PatchVisuals::UnfixedUni1Look(const std::string& key, const Choice& choice)
{
	if (!choice.uni1Source.unfixed || !choice.uni1Effects || IsHud(key) || !IsEffect(key))
		return std::string();

	return WithSuffix(key, kUnfixedUni1EffectSuffix);
}
