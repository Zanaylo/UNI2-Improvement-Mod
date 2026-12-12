#include "Game/Characters/CharaCeiling.h"

#include "Core/Config/ConfigBoot.h"
#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Characters/CharaCeilingPatch.h"
#include "Game/Characters/CharaCeilingSites.h"
#include "Game/Characters/CharaSlots.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

using CharaCeilingSites::Site;
using CharaCeilingSites::Table;

constexpr const char* kSection = "Mods";
constexpr const char* kKey = "WidenCharacterTables";
constexpr size_t kTableAlignment = 16;

struct Edit
{
	uint8_t* at;
	uint8_t bytes[CharaCeilingSites::kLongestSite];
	uint8_t length;
};

char g_status[160] = "not run";
bool g_lifted = false;

void SetStatus(const char* text)
{
	strncpy_s(g_status, text, _TRUNCATE);
}

bool Wanted()
{
	ConfigBoot::Prepare();

	char stored[16] = {};
	Ini::GetString(kSection, kKey, "1", stored, sizeof(stored), Settings::GetIniPath().c_str());

	return stored[0] != '0';
}

uint8_t* Live(const Site& site, uint32_t imageBase)
{
	return reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(imageBase + site.rva));
}

const Site* FirstStranger(uint32_t imageBase)
{
	const Site* const sites = CharaCeilingSites::Sites();

	for (size_t i = 0; i < CharaCeilingSites::SiteCount(); ++i)
	{
		uint8_t live[CharaCeilingSites::kLongestSite] = {};

		if (!TryReadMemory(live, Live(sites[i], imageBase), sites[i].length) ||
			!CharaCeilingPatch::Matches(sites[i], live, imageBase))
			return &sites[i];
	}

	return nullptr;
}

size_t Aligned(size_t bytes)
{
	return (bytes + kTableAlignment - 1) & ~(kTableAlignment - 1);
}

bool AllocateTables(CharaCeilingPatch::Bases& bases)
{
	size_t offsets[CharaCeilingSites::kTables] = {};
	size_t total = 0;

	for (int table = 0; table < CharaCeilingSites::kTables; ++table)
	{
		offsets[table] = total;
		total += Aligned(CharaCeilingPatch::TableBytes(static_cast<Table>(table), CharaSlots::kWideCount));
	}

	uint8_t* const block = static_cast<uint8_t*>(VirtualAlloc(nullptr, total, MEM_COMMIT | MEM_RESERVE,
		PAGE_READWRITE));

	if (block == nullptr)
		return false;

	for (int table = 0; table < CharaCeilingSites::kTables; ++table)
		bases.tables[table] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(block + offsets[table]));

	return true;
}

const Site* PlanEdits(const CharaCeilingPatch::Bases& bases, std::vector<Edit>& edits)
{
	const Site* const sites = CharaCeilingSites::Sites();

	for (size_t i = 0; i < CharaCeilingSites::SiteCount(); ++i)
	{
		Edit edit = { Live(sites[i], bases.image), {}, sites[i].length };

		if (!CharaCeilingPatch::Build(sites[i], bases, CharaSlots::kWideCount, edit.bytes))
			return &sites[i];

		edits.push_back(edit);
	}

	return nullptr;
}

size_t Apply(const std::vector<Edit>& edits)
{
	size_t done = 0;

	while (done < edits.size() && WriteCodeBytes(edits[done].at, edits[done].bytes, edits[done].length))
		++done;

	return done;
}

void Restore(const std::vector<Edit>& edits, size_t written)
{
	const Site* const sites = CharaCeilingSites::Sites();

	for (size_t i = 0; i < written; ++i)
	{
		WriteCodeBytes(edits[i].at, sites[i].stock, sites[i].length);
	}
}

void Refuse(const char* what, const Site* site)
{
	char text[sizeof(g_status)] = {};
	sprintf_s(text, "%s (at uni2.exe+0x%06x), the game keeps its %d characters", what, site->rva,
		CharaSlots::kStockCount);
	SetStatus(text);
}

void Install()
{
	CharaCeilingPatch::Bases bases = {};
	bases.image = static_cast<uint32_t>(GetGameBaseAddress());

	if (bases.image == 0)
	{
		SetStatus("the game module was not found");
		return;
	}

	if (const Site* stranger = FirstStranger(bases.image))
	{
		Refuse("the game's code is not the one this was measured on", stranger);
		return;
	}

	if (!AllocateTables(bases))
	{
		SetStatus("the wider tables could not be allocated");
		return;
	}

	std::vector<Edit> edits;
	edits.reserve(CharaCeilingSites::SiteCount());

	if (const Site* unknown = PlanEdits(bases, edits))
	{
		Refuse("an instruction could not be rewritten", unknown);
		return;
	}

	const size_t written = Apply(edits);

	if (written != edits.size())
	{
		Restore(edits, written);
		Refuse("the game's code could not be written", &CharaCeilingSites::Sites()[written]);
		return;
	}

	CharaSlots::Widen(CharaSlots::kWideCount);
	g_lifted = true;

	char text[sizeof(g_status)] = {};
	sprintf_s(text, "chr000 to chr%03d, %zu places in the game's code moved to the wider tables",
		CharaSlots::kWideCount - 1, edits.size());
	SetStatus(text);
}

}

void CharaCeiling::InstallEarly()
{
	if (!Wanted())
	{
		char text[sizeof(g_status)] = {};
		sprintf_s(text, "off, the game keeps its %d characters", CharaSlots::kStockCount);
		SetStatus(text);
		return;
	}

	Install();
}

void CharaCeiling::Report()
{
	LOG("CharaCeiling: %s", g_status);
}

bool CharaCeiling::Lifted()
{
	return g_lifted;
}

const char* CharaCeiling::StatusText()
{
	return g_status;
}
