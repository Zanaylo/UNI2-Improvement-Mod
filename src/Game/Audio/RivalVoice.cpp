#include "Game/Audio/RivalVoice.h"

#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Audio/RivalVoiceText.h"
#include "Game/Files/DataArchive.h"

#include <cstdint>
#include <mutex>
#include <vector>

namespace {

constexpr const char* kFolder = "data\\chr005";
constexpr const char* kFile = "chr005_se_list.txt";
constexpr const char* kCacheFolder = "Cache\\Voices";
constexpr const char* kCacheFile = "gordeau.txt";
constexpr const char* kInstalled = "installed";

std::mutex g_lock;
std::string g_builtFrom;
std::string g_path;
thread_local bool t_building = false;

std::string Build(const std::string& source)
{
	std::vector<uint8_t> data;

	if (!(source.empty() ? DataArchive::Read(kFolder, kFile, data) : ReadWholeFile(source, data)))
		return std::string();

	std::string text(data.begin(), data.end());

	if (!RivalVoiceText::Always(text))
		return std::string();

	const std::string folder = GetModRootPath(kCacheFolder);
	const std::string path = folder + "\\" + kCacheFile;
	data.assign(text.begin(), text.end());

	return CreateDirectoryTree(folder) && WriteWholeFile(path, data) ? path : std::string();
}

}

bool RivalVoice::Find(const char* path, const std::string& replacement, std::string& out)
{
	if (!g_modVals.gordeauRivalVoice || t_building || path == nullptr || !EndsWithNoCase(path, kFile))
		return false;

	const std::string source = replacement.empty() ? kInstalled : replacement;
	std::lock_guard<std::mutex> guard(g_lock);

	if (g_builtFrom != source)
	{
		t_building = true;
		g_path = Build(replacement);
		t_building = false;
		g_builtFrom = source;
		LOG("RivalVoice: Gordeau's voice set for Wagner %s", g_path.empty() ? "is not in this version" : "is ready");
	}

	if (g_path.empty())
		return false;

	out = g_path;
	return true;
}
