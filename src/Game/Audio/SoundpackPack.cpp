#include "Game/Audio/SoundpackPack.h"

#include <algorithm>
#include <cctype>

namespace {

constexpr char kRoot[] = "UNI2-IM/";
constexpr char kFallbackFolder[] = "Soundpack";

bool SameText(const std::string& left, const std::string& right)
{
	return left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin(), [](char a, char b) {
		return tolower(static_cast<unsigned char>(a)) == tolower(static_cast<unsigned char>(b));
	});
}

std::string ExtensionOf(const std::string& path)
{
	const size_t dot = path.find_last_of('.');
	const size_t slash = path.find_last_of("\\/");

	if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
		return std::string();

	std::string extension = path.substr(dot);
	std::transform(extension.begin(), extension.end(), extension.begin(),
		[](char c) { return static_cast<char>(tolower(static_cast<unsigned char>(c))); });
	return extension;
}

const SoundpackPack::Track* FindTrack(const std::vector<SoundpackPack::Track>& tracks, const std::string& ref)
{
	for (const SoundpackPack::Track& track : tracks)
	{
		if (SameText(track.ref, ref))
			return &track;
	}

	return nullptr;
}

}

bool SoundpackPack::IsGameSlot(const std::string& ref)
{
	return !ref.empty() && std::all_of(ref.begin(), ref.end(), [](char c) { return isdigit(static_cast<unsigned char>(c)) != 0; });
}

std::string SoundpackPack::FolderName(const std::string& name)
{
	std::string kept;

	for (char c : name)
	{
		const unsigned char value = static_cast<unsigned char>(c);

		if (isalnum(value) != 0 || c == ' ' || c == '-' || c == '_')
			kept.push_back(c);
	}

	const size_t first = kept.find_first_not_of(' ');

	if (first == std::string::npos)
		return kFallbackFolder;

	return kept.substr(first, kept.find_last_not_of(' ') - first + 1);
}

SoundpackPack::Plan SoundpackPack::Build(ThemeFile::Theme theme, const std::string& themeId,
	const std::vector<Track>& tracks, const std::string& cover)
{
	Plan plan;
	const std::string packFolder = std::string(kRoot) + "Soundpacks/" + themeId + "/";
	const std::string musicFolder = std::string(kRoot) + "Music/" + FolderName(theme.name.empty() ? themeId : theme.name) + "/";

	for (const ThemeFile::Entry& entry : theme.map)
	{
		if (IsGameSlot(entry.ref))
			continue;

		const Track* const track = FindTrack(tracks, entry.ref);

		if (track == nullptr || track->file.empty())
		{
			plan.missing.push_back(entry.ref);
			continue;
		}

		plan.files.push_back({ track->file, musicFolder + entry.ref + ExtensionOf(track->file) });

		if (track->loopSeconds > 0.0)
			ThemeFile::SetLoop(theme, entry.ref, track->loopSeconds);
	}

	if (!cover.empty())
		plan.files.push_back({ cover, packFolder + "cover" + ExtensionOf(cover) });

	plan.themePath = packFolder + "theme.ini";
	plan.themeText = ThemeFile::Serialize(theme);
	return plan;
}
