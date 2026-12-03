#pragma once

struct IDirectSoundBuffer;

namespace SoundStatusCache
{
	bool Install();
	void OnBufferDestroyed(IDirectSoundBuffer* buffer);
	const char* StatusText();
}
