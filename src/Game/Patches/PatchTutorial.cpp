#include "Game/Patches/PatchTutorial.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Files/DataArchive.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Patches/ScriptConstants.h"

#include <mutex>
#include <vector>

namespace {

constexpr const char* kEnding = "\\grpdat\\tutorial\\_define.txt";
constexpr const char* kFolder = "grpdat\\tutorial";
constexpr const char* kFile = "_define.txt";
constexpr const char* kScriptFolder = "script";
constexpr const char* kCacheFolder = "Cache\\Tutorial";

// The only constant files the tutorial runs before _define.txt (script console, 1.43).
constexpr const char* kConstantFiles[] = {
	"btl_Define.txt", "btl_Define_Chara.txt", "btl_Define_CharaNew.txt"
};

std::mutex g_lock;
std::string g_builtFor;
std::string g_path;

bool EndsWith(const std::string& text, const std::string& ending)
{
	return text.size() >= ending.size() &&
		text.compare(text.size() - ending.size(), ending.size(), ending) == 0;
}

std::string TextOf(const std::vector<uint8_t>& data)
{
	return std::string(data.begin(), data.end());
}

std::string Build(const std::vector<std::string>& heldPaths)
{
	std::vector<uint8_t> tutorial;

	if (!DataArchive::Read(kFolder, kFile, tutorial))
		return std::string();

	std::vector<std::string> installed;
	std::vector<std::string> held;
	std::vector<uint8_t> data;

	for (const char* file : kConstantFiles)
	{
		if (DataArchive::Read(kScriptFolder, file, data))
			installed.push_back(TextOf(data));
	}

	for (const std::string& path : heldPaths)
	{
		if (ReadWholeFile(path, data))
			held.push_back(TextOf(data));
	}

	const std::string constants = ScriptConstants::Missing(installed, held);
	tutorial.insert(tutorial.begin(), constants.begin(), constants.end());

	const std::string folder = GetModRootPath(kCacheFolder);
	const std::string path = folder + "\\" + kFile;

	if (!CreateDirectoryTree(folder) || !WriteWholeFile(path, tutorial))
		return std::string();

	return path;
}

}

// The tutorial scripts are always the installed game's. Without the constants an older patch never had,
// _define.txt stops halfway and no lesson or combo recipe is loaded (1.43 with UNIEL, UNI1 and 1.00).
bool PatchTutorial::Find(const std::string& key, std::string& out)
{
	if (!EndsWith(key, kEnding))
		return false;

	std::vector<std::string> heldPaths;
	std::string signature;

	for (const char* file : kConstantFiles)
	{
		std::string path;

		if (!GamePatches::Find(std::string(kScriptFolder) + "\\" + file, path))
			continue;

		signature += path + "|";
		heldPaths.push_back(path);
	}

	if (heldPaths.empty())
		return false;

	std::lock_guard<std::mutex> guard(g_lock);

	if (g_builtFor != signature)
	{
		g_builtFor = signature;
		g_path = Build(heldPaths);
		LOG("PatchTutorial: %s", g_path.empty() ? "the constants could not be completed" : "the constants were completed");
	}

	out = g_path;
	return !g_path.empty();
}
