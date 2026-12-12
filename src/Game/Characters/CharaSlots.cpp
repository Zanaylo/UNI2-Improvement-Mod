#include "Game/Characters/CharaSlots.h"

#include <cstdio>

namespace {

int g_count = CharaSlots::kStockCount;

}

int CharaSlots::Count()
{
	return g_count;
}

void CharaSlots::Widen(int count)
{
	if (count != kWideCount)
		return;

	g_count = count;
}

std::string CharaSlots::FolderName(int number)
{
	char name[16] = {};
	sprintf_s(name, "chr%03d", number);
	return name;
}
