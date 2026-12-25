#include "Game/Characters/CharacterLock.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Engine/SceneWatch.h"
#include "Game/Patches/GamePatches.h"

#include <bitset>
#include <cstdint>

namespace {

constexpr int kEveryFrames = 10;
constexpr uint32_t kMostCharacters = 256;
constexpr uint32_t kMostCells = 100;
constexpr int kSides = 2;
constexpr uint32_t kStandIn = 0;
constexpr uint32_t kPicking = 0;
constexpr uint32_t kNoCell = 0xffffffff;

int g_frame = 0;
std::bitset<kMostCharacters> g_locked;

uint32_t Read(uintptr_t address)
{
	uint32_t value = 0;
	TryReadDword(reinterpret_cast<const void*>(address), value);
	return value;
}

void Write(uintptr_t address, uint32_t value)
{
	TryWriteDword(reinterpret_cast<void*>(address), value);
}

void UpdateLocks(uintptr_t table)
{
	const uint32_t first = Read(table + GameOffsets::kCharacterTableFirst);
	const uint32_t last = Read(table + GameOffsets::kCharacterTableLast);

	if (first == 0 || last <= first)
		return;

	const uint32_t count = (last - first) / GameOffsets::kCharacterRowStride;

	if (count > kMostCharacters)
		return;

	for (uint32_t character = 0; character < count; ++character)
	{
		const uintptr_t row = first + character * GameOffsets::kCharacterRowStride;
		const uintptr_t unselect = row + GameOffsets::kCharacterRowUnselect;
		const bool missing = Read(row) != 0 && !GamePatches::HasCharacter(static_cast<int>(character));

		if (missing && Read(unselect) == 0)
		{
			Write(unselect, 1);
			g_locked.set(character);
			LOG("CharacterLock: character %u is not in this patch, so it can't be picked", character);
			continue;
		}

		if (!missing && g_locked.test(character))
		{
			Write(unselect, 0);
			g_locked.reset(character);
		}
	}
}

uint32_t CellOf(uintptr_t table, uint32_t character)
{
	const uint32_t columns = Read(table + GameOffsets::kCharacterGridColumns);
	const uint32_t rows = Read(table + GameOffsets::kCharacterGridRows);
	const uint32_t grid = Read(table + GameOffsets::kCharacterGrid);

	if (grid == 0 || columns > kMostCells || rows > kMostCells || columns * rows > kMostCells)
		return kNoCell;

	for (uint32_t cell = 0; cell < columns * rows; ++cell)
	{
		const uint32_t row = Read(grid + cell / columns * GameOffsets::kCharacterGridRowStride);

		if (row != 0 && Read(row + cell % columns * sizeof(uint32_t)) == character)
			return cell;
	}

	return kNoCell;
}

// The game only keeps a locked character away from the cursor when the cursor moves or the screen opens, and
// Training loads the picked patch up to half a second after that.
void MoveCursors(uintptr_t table)
{
	for (int side = 0; side < kSides; ++side)
	{
		const uintptr_t at = RvaToAddress(GameOffsets::kCharaSelectSides) + side * GameOffsets::kCharaSelectSideStride;
		const uint32_t character = Read(at + GameOffsets::kCharaSelectSideChara);

		if (Read(at + GameOffsets::kCharaSelectSideState) != kPicking || character >= kMostCharacters ||
			!g_locked.test(character))
		{
			continue;
		}

		const uint32_t cell = CellOf(table, kStandIn);

		if (cell == kNoCell)
			return;

		Write(at - GameOffsets::kCharaSelectSideCellBefore, cell);
		Write(at - GameOffsets::kCharaSelectSideRefreshBefore, 1);
	}
}

}

void CharacterLock::Update()
{
	if (++g_frame % kEveryFrames != 0)
		return;

	const uintptr_t table = RvaToAddress(GameOffsets::kCharacterTable);

	UpdateLocks(table);

	if (g_locked.none() || SceneWatch::Current() != GameOffsets::kSceneCharaSelect || OnlineState::HasSession())
		return;

	MoveCursors(table);
}
