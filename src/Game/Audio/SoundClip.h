#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace SoundClip
{
	constexpr float kFullGain = 1.0f;

	enum Outcome
	{
		Outcome_Played,
		Outcome_Undecodable,
		Outcome_NoDevice,
	};

	Outcome PlayFile(const std::string& path, float gain, char* why, int whySize);
	Outcome PlayBytes(const std::vector<uint8_t>& bytes, float gain, char* why, int whySize);
}
