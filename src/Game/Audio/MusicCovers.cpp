#include "Game/Audio/MusicCovers.h"

#include "Core/FileSystem.h"
#include "Core/Text/TrKey.h"
#include "Core/logger.h"
#include "Core/utils.h"

#include <Windows.h>

namespace {

std::string ModRoot()
{
	std::string root = GetModRootPath();

	while (!root.empty() && (root.back() == '\\' || root.back() == '/'))
		root.pop_back();

	return root;
}

bool Exists(const std::string& path)
{
	const DWORD attributes = GetFileAttributesA(path.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::string FolderOf(const std::string& path)
{
	const size_t slash = path.find_last_of("\\/");
	return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

bool InSameFolder(const std::string& left, const std::string& right)
{
	return _stricmp(FolderOf(left).c_str(), FolderOf(right).c_str()) == 0;
}

void RemoveOtherVariants(CoverPaths::Kind kind, const std::string& name, const std::string& kept)
{
	for (const std::string& path : CoverPaths::Candidates(kind, name, ModRoot()))
	{
		if (_stricmp(path.c_str(), kept.c_str()) == 0 || !InSameFolder(path, kept) || !Exists(path))
			continue;

		DeleteFileA(path.c_str());
	}
}

}

std::string MusicCovers::Find(CoverPaths::Kind kind, const std::string& name)
{
	for (const std::string& path : CoverPaths::Candidates(kind, name, ModRoot()))
	{
		if (Exists(path))
			return path;
	}

	return std::string();
}

bool MusicCovers::Set(CoverPaths::Kind kind, const std::string& name, const std::string& image,
	std::string& outError)
{
	const std::string target = CoverPaths::Target(kind, name, ModRoot(), image);

	if (target.empty())
	{
		outError = TrKey("That file is not a PNG, JPG or BMP image.");
		return false;
	}

	if (!Exists(image))
	{
		outError = TrKey("The image could not be found.");
		return false;
	}

	if (!CreateDirectoryTree(FolderOf(target).c_str()))
	{
		outError = TrKey("The covers folder could not be created.");
		return false;
	}

	if (_stricmp(target.c_str(), image.c_str()) != 0 && CopyFileA(image.c_str(), target.c_str(), FALSE) == 0)
	{
		outError = TrKey("The image could not be copied.");
		LOG("MusicCovers: could not copy %s to %s (error %lu)", image.c_str(), target.c_str(), GetLastError());
		return false;
	}

	RemoveOtherVariants(kind, name, target);
	LOG("MusicCovers: %s now uses %s", name.c_str(), target.c_str());
	return true;
}

bool MusicCovers::Clear(CoverPaths::Kind kind, const std::string& name)
{
	const std::string target = CoverPaths::Target(kind, name, ModRoot(), "cover.png");

	if (target.empty())
		return false;

	for (const std::string& path : CoverPaths::Candidates(kind, name, ModRoot()))
	{
		if (InSameFolder(path, target) && Exists(path))
			DeleteFileA(path.c_str());
	}

	return true;
}
