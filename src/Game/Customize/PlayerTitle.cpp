#include "Game/Customize/PlayerTitle.h"

#include "Core/utils.h"
#include "Game/Engine/GameState.h"

#include <cstdint>

namespace {

bool Copy(uintptr_t rva, char (&out)[GameOffsets::kCardTitleTextBytes])
{
	if (!TryReadMemory(out, reinterpret_cast<const void*>(RvaToAddress(rva)), sizeof(out)))
		return false;

	out[sizeof(out) - 1] = '\0';
	return out[0] != '\0';
}

}

bool PlayerTitle::Read(int side, char (&shiftJis)[GameOffsets::kCardTitleTextBytes])
{
	return Copy(GameOffsets::kPlayerInfoObjects + side * GameOffsets::kPlayerInfoStride +
		GameOffsets::kPlayerInfoTitle, shiftJis);
}
