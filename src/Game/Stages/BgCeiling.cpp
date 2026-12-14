#include "Game/Stages/BgCeiling.h"

#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/BaseRelocations.h"
#include "Hooks/CompareTrampoline.h"

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr const char* kSection = "Stages";
constexpr const char* kKey = "WidenStageTable";

constexpr size_t kSlotBytes = sizeof(uint32_t);
constexpr uint8_t kInt3 = 0xcc;
constexpr uint8_t kBelowCount = 0x63;
constexpr uint8_t kAtCount = 0x64;
constexpr size_t kFunctionWindow = 0x8000;
constexpr int kLeastTableSites = 60;
constexpr int kMostTableSites = 140;
constexpr int kLeastListSites = 4;
constexpr int kMostListSites = 24;
constexpr int kLeastBoundSites = 30;
constexpr int kMostBoundSites = 90;
constexpr int kPaddedNumbers = 0x10000;
constexpr int kPaddedListEntries = 0x1000;
constexpr size_t kRecordBytes = 0x240;
constexpr int kCellSlots = kPaddedListEntries;
constexpr uint8_t kStoreIndexed = 0x89;
constexpr uint8_t kModMask = 0xc7;
constexpr uint8_t kFramedSib = 0x84;
constexpr uint8_t kFramedDisp = 0x85;
constexpr uint8_t kNoBase = 0x05;
constexpr uint8_t kScaleFour = 0x80;
constexpr uint8_t kModClear = 0x3f;
constexpr int32_t kLeastFrameDisp = -0x2000;
constexpr int32_t kMostFrameDisp = -0x100;
constexpr int kCellFunctions = 2;
constexpr int kLeastCellSites = 2;
constexpr int kMostCellSites = 12;
constexpr int kLeastRandomArrays = 2;
constexpr int kMostRandomArrays = 6;
constexpr uint8_t kStageRecordDivisor[] = { 0xb8, 0x93, 0x24, 0x49, 0x92 };
constexpr int kPoolArrays = 1;
constexpr uint8_t kCmpImm32 = 0x81;
constexpr uint8_t kCmpRegisterForm = 0xf8;
constexpr uint8_t kRegisterMask = 0xf8;
constexpr size_t kCmpOperandOffset = 2;
constexpr int kLeastEndBounds = 1;
constexpr int kMostEndBounds = 4;

using Bound = CompareTrampoline::Site;

struct Cell
{
	uint8_t* modrm;
	uint8_t* disp;
};

uint8_t* g_text = nullptr;
size_t g_textBytes = 0;

bool g_lifted = false;
bool g_restacked = false;
uintptr_t g_table = 0;
char g_status[224] = "the game's hundred stage numbers";

bool TakeText()
{
	const uintptr_t base = GetGameBaseAddress();

	if (base == 0)
		return false;

	const IMAGE_DOS_HEADER* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);

	if (dos->e_magic != IMAGE_DOS_SIGNATURE)
		return false;

	const IMAGE_NT_HEADERS* const nt =
		reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);

	if (nt->Signature != IMAGE_NT_SIGNATURE)
		return false;

	const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);

	for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
	{
		if (memcmp(section->Name, ".text", 6) != 0)
			continue;

		g_text = reinterpret_cast<uint8_t*>(base + section->VirtualAddress);
		g_textBytes = section->Misc.VirtualSize;

		return g_textBytes > kFunctionWindow;
	}

	return false;
}

bool Poke(void* at, const void* bytes, size_t size)
{
	return WriteCodeBytes(at, bytes, size);
}

void Sites(uint32_t wanted, const std::vector<size_t>& relocations, std::vector<uint8_t*>& out)
{
	// Restrict to PE base relocations so ASLR bases cannot collide with unrelated instruction bytes.
	for (size_t at : relocations)
	{
		if (at + sizeof(wanted) <= g_textBytes && memcmp(g_text + at, &wanted, sizeof(wanted)) == 0)
			out.push_back(g_text + at);
	}
}

bool ComparesRegister(const uint8_t* operand)
{
	if (operand - g_text < static_cast<ptrdiff_t>(kCmpOperandOffset))
		return false;

	const uint8_t* const instruction = operand - kCmpOperandOffset;

	return instruction[0] == kCmpImm32 && (instruction[1] & kRegisterMask) == kCmpRegisterForm;
}

void EndBounds(uint32_t tableEnd, const std::vector<size_t>& relocations, std::vector<uint8_t*>& out)
{
	std::vector<uint8_t*> sites;
	Sites(tableEnd, relocations, sites);

	// The game's own global just past the table is read and written through this same address.
	for (uint8_t* const site : sites)
	{
		if (ComparesRegister(site))
			out.push_back(site);
	}
}

bool ContainsSite(const std::vector<uint8_t*>& sites, const uint8_t* low, const uint8_t* high)
{
	const auto it = std::lower_bound(sites.begin(), sites.end(), low);

	return it != sites.end() && *it + sizeof(uint32_t) <= high;
}

bool Holds(const uint8_t* at, const std::vector<uint8_t*>& tableSites,
	const std::vector<uint8_t*>& listSites)
{
	const uint8_t* const floor = at - g_text > static_cast<ptrdiff_t>(kFunctionWindow)
		? at - kFunctionWindow : g_text;

	const uint8_t* low = at;

	while (low > floor && !(low[-1] == kInt3 && low[0] != kInt3))
		--low;

	const uint8_t* const ceiling = g_text + g_textBytes - 3;
	const uint8_t* const roof = ceiling - at > static_cast<ptrdiff_t>(kFunctionWindow)
		? at + kFunctionWindow : ceiling;

	const uint8_t* high = at;

	while (high < roof && !(high[0] == kInt3 && high[1] == kInt3 && high[2] == kInt3))
		++high;

	return ContainsSite(tableSites, low, high) || ContainsSite(listSites, low, high);
}

bool Decoded(uint8_t* at, Bound& out)
{
	if (!CompareTrampoline::Decode(at, out))
		return false;

	return out.counted == kBelowCount || out.counted == kAtCount;
}

void Bounds(const std::vector<uint8_t*>& tableSites, const std::vector<uint8_t*>& listSites,
	std::vector<Bound>& out)
{
	for (size_t at = 0; at + CompareTrampoline::kLongestSite <= g_textBytes; ++at)
	{
		Bound bound = {};

		if (!Decoded(g_text + at, bound) || !Holds(g_text + at, tableSites, listSites))
			continue;

		out.push_back(bound);
	}
}

bool Lift(const Bound& bound, uint8_t* trampoline, int ceiling)
{
	const int32_t wanted = bound.counted == kAtCount ? ceiling : ceiling - 1;

	return CompareTrampoline::Emit(bound, trampoline, wanted);
}

uint8_t* Widened(uintptr_t stock, int entries, int padded, uint32_t beyond)
{
	uint8_t* const wide = static_cast<uint8_t*>(VirtualAlloc(nullptr,
		static_cast<size_t>(padded) * kSlotBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));

	if (wide == nullptr)
		return nullptr;

	memcpy(wide, reinterpret_cast<const void*>(stock),
		static_cast<size_t>(BgCeiling::kStockNumbers) * kSlotBytes);

	if (beyond == 0)
		return wide;

	uint32_t* const slot = reinterpret_cast<uint32_t*>(wide);

	for (int i = entries; i < padded; ++i)
		slot[i] = beyond;

	return wide;
}

bool Framed(const uint8_t* at, int32_t disp)
{
	int32_t held = 0;
	memcpy(&held, at, sizeof(held));

	return held == disp;
}

bool Cellular(uint8_t* disp, Cell& out)
{
	uint8_t* const sib = disp - 1;

	if ((sib[-1] & kModMask) == kFramedSib && (sib[0] & 0x07) == kNoBase)
	{
		out.modrm = sib - 1;
		out.disp = disp;
		return true;
	}

	if ((sib[0] & kModMask) == kFramedDisp)
	{
		out.modrm = sib;
		out.disp = disp;
		return true;
	}

	return false;
}

bool Listed(const std::vector<int32_t>& disps, int32_t disp)
{
	for (const int32_t held : disps)
	{
		if (held == disp)
			return true;
	}

	return false;
}

void CellArrays(uint8_t* low, uint8_t* high, std::vector<int32_t>& out)
{
	for (uint8_t* at = low; at + 7 <= high; ++at)
	{
		if (at[0] != kStoreIndexed || (at[1] & kModMask) != kFramedSib)
			continue;

		if ((at[2] & 0x07) != kNoBase || (at[2] & 0xc0) != kScaleFour)
			continue;

		int32_t held = 0;
		memcpy(&held, at + 3, sizeof(held));

		if (held < kLeastFrameDisp || held > kMostFrameDisp || Listed(out, held))
			continue;

		out.push_back(held);
	}
}

void Gather(uint8_t* low, uint8_t* high, int32_t disp, std::vector<Cell>& out)
{
	for (uint8_t* at = low + 2; at + sizeof(disp) <= high; ++at)
	{
		Cell cell = {};

		if (Framed(at, disp) && Cellular(at, cell))
			out.push_back(cell);
	}
}

bool Claimed(const std::vector<std::vector<Cell> >& groups, const uint8_t* disp)
{
	for (const std::vector<Cell>& group : groups)
	{
		for (const Cell& cell : group)
		{
			if (cell.disp == disp)
				return true;
		}
	}

	return false;
}

void Extent(uint8_t* at, uint8_t*& low, uint8_t*& high)
{
	const uint8_t* const floor = at - g_text > static_cast<ptrdiff_t>(kFunctionWindow)
		? at - kFunctionWindow : g_text;

	low = at;

	while (low > floor && !(low[-1] == kInt3 && low[0] != kInt3))
		--low;

	uint8_t* const ceiling = g_text + g_textBytes - 3;
	const uint8_t* const roof = ceiling - at > static_cast<ptrdiff_t>(kFunctionWindow)
		? at + kFunctionWindow : ceiling;

	high = at;

	while (high < roof && !(high[0] == kInt3 && high[1] == kInt3 && high[2] == kInt3))
		++high;
}

bool Seen(const std::vector<uint8_t*>& seen, const uint8_t* low)
{
	for (const uint8_t* const held : seen)
	{
		if (held == low)
			return true;
	}

	return false;
}

void Cells(const std::vector<uint8_t*>& listSites, std::vector<std::vector<Cell> >& out)
{
	std::vector<uint8_t*> seen;

	for (uint8_t* const site : listSites)
	{
		uint8_t* low = nullptr;
		uint8_t* high = nullptr;
		Extent(site, low, high);

		if (Seen(seen, low))
			continue;

		std::vector<int32_t> disps;
		CellArrays(low, high, disps);

		if (disps.empty())
			continue;

		seen.push_back(low);

		std::vector<Cell> found;
		Gather(low, high, disps.front(), found);

		out.push_back(found);
	}
}

void FunctionCells(uint8_t* low, uint8_t* high, const std::vector<std::vector<Cell> >& claimed,
	std::vector<std::vector<Cell> >& out)
{
	std::vector<int32_t> disps;
	CellArrays(low, high, disps);

	for (const int32_t disp : disps)
	{
		std::vector<Cell> found;
		Gather(low, high, disp, found);

		if (found.empty() || Claimed(claimed, found.front().disp) || Claimed(out, found.front().disp))
			continue;

		out.push_back(found);
	}
}

void TableCells(const std::vector<uint8_t*>& tableSites,
	const std::vector<std::vector<Cell> >& claimed, std::vector<std::vector<Cell> >& out)
{
	std::vector<uint8_t*> seen;

	for (uint8_t* const site : tableSites)
	{
		uint8_t* low = nullptr;
		uint8_t* high = nullptr;
		Extent(site, low, high);

		if (Seen(seen, low))
			continue;

		seen.push_back(low);
		FunctionCells(low, high, claimed, out);
	}
}

void DivisorSites(std::vector<uint8_t*>& out)
{
	for (size_t at = 0; at + sizeof(kStageRecordDivisor) <= g_textBytes; ++at)
	{
		if (memcmp(g_text + at, kStageRecordDivisor, sizeof(kStageRecordDivisor)) == 0)
			out.push_back(g_text + at);
	}
}

void PoolCells(const std::vector<std::vector<Cell> >& claimed, std::vector<std::vector<Cell> >& out)
{
	std::vector<uint8_t*> sites;
	DivisorSites(sites);

	std::vector<uint8_t*> seen;

	for (uint8_t* const site : sites)
	{
		uint8_t* low = nullptr;
		uint8_t* high = nullptr;
		Extent(site, low, high);

		if (Seen(seen, low))
			continue;

		seen.push_back(low);
		FunctionCells(low, high, claimed, out);
	}
}

bool WellFormed(const std::vector<std::vector<Cell> >& groups)
{
	for (const std::vector<Cell>& one : groups)
	{
		const int found = static_cast<int>(one.size());

		if (found < kLeastCellSites || found > kMostCellSites)
			return false;
	}

	return true;
}

bool Restack(const std::vector<Cell>& cells)
{
	uint8_t* const buffer = static_cast<uint8_t*>(VirtualAlloc(nullptr,
		static_cast<size_t>(kCellSlots) * kSlotBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));

	if (buffer == nullptr)
		return false;

	const uint32_t now = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(buffer));

	for (const Cell& cell : cells)
	{
		const uint8_t modrm = static_cast<uint8_t>(cell.modrm[0] & kModClear);

		if (!Poke(cell.modrm, &modrm, sizeof(modrm)) || !Poke(cell.disp, &now, sizeof(now)))
			return false;
	}

	return true;
}

int Repoint(const std::vector<uint8_t*>& sites, const uint8_t* wide)
{
	const uint32_t now = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(wide));
	int done = 0;

	for (uint8_t* const site : sites)
		done += Poke(site, &now, sizeof(now)) ? 1 : 0;

	return done;
}

bool Wanted()
{
	char stored[16] = {};

	Ini::GetString(kSection, kKey, "1", stored, sizeof(stored),
		Settings::GetIniPath().c_str());

	return stored[0] != '0';
}

}

bool BgCeiling::Initialize()
{
	if (!Wanted())
	{
		strncpy_s(g_status, "off, the game keeps its 100 stage limit", _TRUNCATE);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	if (!TakeText())
	{
		strncpy_s(g_status, "the game's code could not be read", _TRUNCATE);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	const uintptr_t table = RvaToAddress(GameOffsets::kBgRecordTable);
	const uintptr_t list = RvaToAddress(GameOffsets::kBgSelectList);

	if (!IsAddressInGameModule(table) || !IsAddressInGameModule(list))
	{
		strncpy_s(g_status, "the stage table is not where this game version expects it", _TRUNCATE);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	std::vector<size_t> relocations;

	if (!BaseRelocations::InRange(GetGameBaseAddress(), GetGameModuleSize(),
		reinterpret_cast<uintptr_t>(g_text), g_textBytes, relocations))
	{
		strncpy_s(g_status, "the game's relocation table could not be read", _TRUNCATE);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	std::vector<uint8_t*> tableSites;
	std::vector<uint8_t*> listSites;
	std::vector<uint8_t*> endSites;
	Sites(static_cast<uint32_t>(table), relocations, tableSites);
	Sites(static_cast<uint32_t>(list), relocations, listSites);
	EndBounds(static_cast<uint32_t>(table + kStockNumbers * kSlotBytes), relocations, endSites);

	std::vector<Bound> bounds;
	Bounds(tableSites, listSites, bounds);

	std::vector<std::vector<Cell> > cells;
	Cells(listSites, cells);

	std::vector<std::vector<Cell> > randoms;
	TableCells(tableSites, cells, randoms);

	std::vector<std::vector<Cell> > taken = cells;
	taken.insert(taken.end(), randoms.begin(), randoms.end());

	std::vector<std::vector<Cell> > pools;
	PoolCells(taken, pools);

	const int tableCount = static_cast<int>(tableSites.size());
	const int listCount = static_cast<int>(listSites.size());
	const int boundCount = static_cast<int>(bounds.size());
	const int cellCount = static_cast<int>(cells.size());
	const int randomCount = static_cast<int>(randoms.size());
	const int poolCount = static_cast<int>(pools.size());
	const int endCount = static_cast<int>(endSites.size());

	LOG("BgCeiling: %d table reference(s), %d list reference(s), %d bound check(s), %d picker "
		"list(s), %d random pick array(s), %d stage pool array(s), %d loop(s) to the table's end", tableCount,
		listCount, boundCount, cellCount, randomCount, poolCount, endCount);

	const bool randomsOk = randomCount >= kLeastRandomArrays && randomCount <= kMostRandomArrays &&
		WellFormed(randoms);

	if (!randomsOk)
	{
		sprintf_s(g_status, "the random stage pick does not look the way the mod expects (%d list(s)), "
			"so the 100 stage limit stays", randomCount);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	if (tableCount < kLeastTableSites || tableCount > kMostTableSites ||
		listCount < kLeastListSites || listCount > kMostListSites ||
		boundCount < kLeastBoundSites || boundCount > kMostBoundSites ||
		endCount < kLeastEndBounds || endCount > kMostEndBounds)
	{
		sprintf_s(g_status, "this game version reads the stage table in a way the mod does not know "
			"(%d/%d/%d/%d), so the 100 stage limit stays", tableCount, listCount, boundCount, endCount);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	const bool cellsOk = cellCount == kCellFunctions && WellFormed(cells);
	const bool poolsOk = poolCount == kPoolArrays && WellFormed(pools);

	uint8_t* const empty = static_cast<uint8_t*>(VirtualAlloc(nullptr, kRecordBytes,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));

	if (empty == nullptr)
	{
		strncpy_s(g_status, "the empty stage entry could not be created", _TRUNCATE);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	uint8_t* const wideTable = Widened(table, kWideNumbers, kPaddedNumbers,
		static_cast<uint32_t>(reinterpret_cast<uintptr_t>(empty)));

	uint8_t* const wideList = Widened(list, kWideListEntries, kPaddedListEntries, 0);
	uint8_t* const trampolines = static_cast<uint8_t*>(VirtualAlloc(nullptr,
		bounds.size() * CompareTrampoline::kBytes, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));

	if (wideTable == nullptr || wideList == nullptr || trampolines == nullptr)
	{
		strncpy_s(g_status, "the bigger stage table could not be created", _TRUNCATE);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	int lifted = 0;

	for (size_t i = 0; i < bounds.size(); ++i)
		lifted += Lift(bounds[i], trampolines + i * CompareTrampoline::kBytes, kWideNumbers) ? 1 : 0;

	// The game frees the records from the table's start to this end on every reload; left at the
	// stock end it freed one record at base 0x400000 and ran into the shared empty one when GE-Proton
	// loaded uni2.exe at 0x779b0000 (crash in RtlFreeHeap, 2026-12-13).
	const int repointed = Repoint(tableSites, wideTable) + Repoint(listSites, wideList) +
		Repoint(endSites, wideTable + kWideNumbers * kSlotBytes);

	if (lifted != boundCount || repointed != tableCount + listCount + endCount)
	{
		sprintf_s(g_status, "only %d of %d limit check(s) and %d of %d reference(s) were changed, "
			"so the game is only half changed", lifted, boundCount, repointed,
			tableCount + listCount + endCount);
		LOG("BgCeiling: %s", g_status);
		return false;
	}

	g_lifted = true;
	g_restacked = cellsOk && poolsOk;
	g_table = reinterpret_cast<uintptr_t>(wideTable);

	for (const std::vector<Cell>& one : cells)
		g_restacked = g_restacked && Restack(one);

	for (const std::vector<Cell>& one : pools)
		g_restacked = g_restacked && Restack(one);

	int randomsMoved = 0;

	for (const std::vector<Cell>& one : randoms)
		randomsMoved += Restack(one) ? 1 : 0;

	sprintf_s(g_status, "%d stage numbers, %d picker entries (was %d)", kWideNumbers,
		ListEntries(), kStockNumbers);

	LOG("BgCeiling: %s - %d reference(s) repointed, %d bound check(s) lifted, %d picker list(s), "
		"%d stage pool array(s) and %d of %d random pick array(s) moved off the stack", g_status, repointed,
		lifted, g_restacked ? cellCount : 0, g_restacked ? poolCount : 0, randomsMoved, randomCount);

	return true;
}

bool BgCeiling::Lifted()
{
	return g_lifted;
}

int BgCeiling::Numbers()
{
	return g_lifted ? kWideNumbers : kStockNumbers;
}

bool BgCeiling::Restacked()
{
	return g_restacked;
}

uintptr_t BgCeiling::RecordTable()
{
	return g_table != 0 ? g_table : RvaToAddress(GameOffsets::kBgRecordTable);
}

int BgCeiling::ListEntries()
{
	return g_lifted && g_restacked ? kWideListEntries : kStockNumbers;
}

const char* BgCeiling::StatusText()
{
	return g_status;
}
