#include "Game/Characters/GameRoster.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"

#include <cstdint>

namespace {

constexpr uint32_t kMostCharacters = 256;

}

std::vector<int> GameRoster::Numbers()
{
	uint32_t range[2] = {};

	if (!TryReadMemory(range, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kCharacterNumbers)),
		sizeof(range)) || range[1] <= range[0])
		return {};

	const uint32_t count = (range[1] - range[0]) / sizeof(int);

	if (count > kMostCharacters)
		return {};

	std::vector<int> numbers(count);

	if (!TryReadMemory(numbers.data(), reinterpret_cast<const void*>(static_cast<uintptr_t>(range[0])),
		count * sizeof(int)))
		return {};

	return numbers;
}
