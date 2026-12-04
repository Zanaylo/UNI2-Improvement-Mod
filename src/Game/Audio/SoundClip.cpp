#include "Game/Audio/SoundClip.h"

#include "Core/SoundOutput.h"
#include "Game/Audio/AudioFile.h"
#include "Game/Audio/PcmGain.h"

#include <utility>

namespace {

SoundClip::Outcome Play(AudioFile::Pcm& pcm, float gain)
{
	if (PcmGain::IsSilent(gain))
		return SoundClip::Outcome_Played;

	PcmGain::Apply(pcm.samples, gain);

	if (!SoundOutput::Play(std::move(pcm.samples), pcm.channels, pcm.rate))
		return SoundClip::Outcome_NoDevice;

	return SoundClip::Outcome_Played;
}

}

SoundClip::Outcome SoundClip::PlayFile(const std::string& path, float gain, char* why, int whySize)
{
	AudioFile::Pcm pcm = {};

	if (!AudioFile::Decode(path, pcm, why, whySize))
		return Outcome_Undecodable;

	return Play(pcm, gain);
}

SoundClip::Outcome SoundClip::PlayBytes(const std::vector<uint8_t>& bytes, float gain, char* why, int whySize)
{
	AudioFile::Pcm pcm = {};

	if (!AudioFile::DecodeBytes(bytes, pcm, why, whySize))
		return Outcome_Undecodable;

	return Play(pcm, gain);
}
