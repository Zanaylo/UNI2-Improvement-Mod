#pragma once

namespace SoundOwners
{
	int Count();
	int At(int index);
	int IndexOf(int owner);

	bool Has(int owner);
	bool IsFighter(int owner);
	bool IsMbtlAnnouncer(int owner);
	bool IsInstalled(int owner);

	const char* Name(int owner);
}
