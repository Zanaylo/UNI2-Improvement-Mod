#include "Game/Audio/CoverPaths.h"

#include <cctype>

namespace {

constexpr const char* kCoverStem = "cover";
constexpr const char* kExtensions[] = { "png", "jpg", "bmp" };

std::string Lower(std::string text)
{
	for (char& c : text)
		c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

	return text;
}

std::string ExtensionOf(const std::string& path)
{
	const size_t slash = path.find_last_of("\\/");
	const size_t dot = path.find_last_of('.');

	if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
		return std::string();

	return Lower(path.substr(dot + 1));
}

std::string StoredExtension(const std::string& image)
{
	const std::string extension = ExtensionOf(image);
	return extension == "jpeg" ? std::string("jpg") : extension;
}

bool IsSafeName(const std::string& name)
{
	if (name.empty() || name == "." || name == "..")
		return false;

	for (const char c : name)
	{
		if (c == '\\' || c == '/' || c == ':' || static_cast<unsigned char>(c) < 0x20)
			return false;
	}

	return name.find("..") == std::string::npos;
}

std::string Join(const std::string& left, const std::string& right)
{
	return left + "\\" + right;
}

std::string CoversFolder(const std::string& modRoot)
{
	return Join(Join(modRoot, "Music"), "Covers");
}

std::string SoundpackFolder(const std::string& modRoot, const std::string& name)
{
	return Join(Join(modRoot, "Soundpacks"), name);
}

std::string MusicFolder(const std::string& modRoot, const std::string& name)
{
	return Join(Join(modRoot, "Music"), name);
}

}

bool CoverPaths::IsImage(const std::string& path)
{
	const std::string extension = StoredExtension(path);

	for (const char* known : kExtensions)
	{
		if (extension == known)
			return true;
	}

	return false;
}

std::vector<std::string> CoverPaths::Candidates(Kind kind, const std::string& name, const std::string& modRoot)
{
	std::vector<std::string> paths;

	if (!IsSafeName(name))
		return paths;

	const std::string cover = std::string(kCoverStem) + ".";

	if (kind == Kind::Soundpack)
	{
		for (const char* extension : kExtensions)
			paths.push_back(Join(SoundpackFolder(modRoot, name), cover + extension));

		return paths;
	}

	for (const char* extension : kExtensions)
		paths.push_back(Join(CoversFolder(modRoot), name + "." + extension));

	for (const char* extension : kExtensions)
		paths.push_back(Join(MusicFolder(modRoot, name), cover + extension));

	return paths;
}

std::string CoverPaths::Target(Kind kind, const std::string& name, const std::string& modRoot,
	const std::string& image)
{
	if (!IsSafeName(name) || !IsImage(image))
		return std::string();

	const std::string extension = StoredExtension(image);

	if (kind == Kind::Soundpack)
		return Join(SoundpackFolder(modRoot, name), std::string(kCoverStem) + "." + extension);

	return Join(CoversFolder(modRoot), name + "." + extension);
}
