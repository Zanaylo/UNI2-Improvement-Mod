#pragma once

namespace OldSoundNumbers
{
	bool Install();

	int Now(const char* group, int index);
	void NoteSilent(const void* manager, const char* group, int index);
}
