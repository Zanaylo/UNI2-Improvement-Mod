#pragma once

#include "Game/Audio/SoundpackPack.h"

#include <string>
#include <vector>

namespace SoundpackEdit
{
	std::vector<int> Scenes();

	bool Create(const std::string& name, int firstTrack, std::string& outError);
	bool Holds(const char* id, int bgm);
	bool AddTrack(const char* id, int bgm, std::string& outError);
	bool AddRef(const char* id, const std::string& ref, std::string& outError);
	bool RemoveTrack(const char* id, int bgm);
	bool SetScene(const char* id, int bgm, int scene);
	bool Delete(const char* id, std::string& outError);

	std::vector<SoundpackPack::Track> TracksOf(const char* id);
}
