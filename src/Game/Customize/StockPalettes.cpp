#include "Game/Customize/StockPalettes.h"

#include "Core/logger.h"
#include "Game/Tables/CharaTables.h"
#include "Game/Customize/ColorCustomize.h"
#include "Game/Files/DataArchive.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

namespace {

constexpr const char* kFolder = "_coloredit";

constexpr size_t kHeaderBytes = 16;
constexpr size_t kRowBytes = StockPalettes::kColours * 4;
constexpr size_t kCountOffset = 12;

struct Character
{
	std::vector<uint8_t> rows;
	int count = 0;
	int stored = 0;
};

std::map<int, Character> g_characters;
std::map<int, Character> g_companions;

int DistinctRows(const std::vector<uint8_t>& rows, int stored)
{
	const int limit = stored < ColorCustomize::kStockLimit ? stored : ColorCustomize::kStockLimit;

	int distinct = 1;

	for (int row = 1; row < limit; ++row)
	{
		if (memcmp(rows.data() + row * kRowBytes, rows.data(), kRowBytes) != 0)
			distinct = row + 1;
	}

	return distinct;
}

bool Parse(const std::vector<uint8_t>& data, Character& out)
{
	if (data.size() < kHeaderBytes + kRowBytes)
		return false;

	uint32_t stored = 0;
	memcpy(&stored, data.data() + kCountOffset, sizeof(stored));

	if (stored == 0 || data.size() < kHeaderBytes + stored * kRowBytes)
		return false;

	const size_t keep = stored < ColorCustomize::kStockLimit ? stored : ColorCustomize::kStockLimit;

	out.rows.assign(data.begin() + kHeaderBytes,
		data.begin() + kHeaderBytes + stored * kRowBytes);

	out.stored = static_cast<int>(stored);
	out.count = DistinctRows(out.rows, static_cast<int>(keep));
	return true;
}

const Character* Find(const std::map<int, Character>& table, int chara)
{
	const auto found = table.find(chara);
	if (found == table.end() || found->second.count == 0)
		return nullptr;

	return &found->second;
}

bool LoadFile(std::map<int, Character>& table, int chara, const char* pattern, bool quiet = false)
{
	if (chara < 0 || chara >= CharaTables::GetCharaCount())
		return false;

	if (table.find(chara) != table.end())
		return table[chara].count > 0;

	Character& character = table[chara];

	char file[32] = {};
	sprintf_s(file, pattern, chara);

	std::vector<uint8_t> data;

	if (!DataArchive::Read(kFolder, file, data) || !Parse(data, character))
	{
		if (!quiet)
			LOG("coloredit: %s could not be read", file);

		return false;
	}

	return true;
}

}

bool StockPalettes::Load(int chara)
{
	return LoadFile(g_characters, chara, "chr%03d.pal");
}

bool StockPalettes::LoadCompanion(int chara)
{
	return LoadFile(g_companions, chara, "chr%03d_p1.pal", true);
}

int StockPalettes::GetCount(int chara)
{
	const Character* const character = Find(g_characters, chara);
	if (character == nullptr)
		return 0;

	return character->count;
}

const uint8_t* StockPalettes::GetRow(int chara, int palette)
{
	const Character* const character = Find(g_characters, chara);
	if (character == nullptr || palette < 0 || palette >= character->count)
		return nullptr;

	return character->rows.data() + static_cast<size_t>(palette) * kRowBytes;
}

const uint8_t* StockPalettes::GetCompanionRow(int chara, int palette)
{
	const Character* const character = Find(g_companions, chara);
	if (character == nullptr || palette < 0 || palette >= character->count)
		return nullptr;

	return character->rows.data() + static_cast<size_t>(palette) * kRowBytes;
}

int StockPalettes::GetStoredCount(int chara)
{
	const Character* const character = Find(g_characters, chara);

	return character == nullptr ? 0 : character->stored;
}

const uint8_t* StockPalettes::GetStoredRows(int chara)
{
	const Character* const character = Find(g_characters, chara);

	return character == nullptr ? nullptr : character->rows.data();
}
