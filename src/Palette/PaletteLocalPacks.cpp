#include "Palette/PaletteLocalPacks.h"

#include "Core/FileSystem.h"
#include "Core/Formats/Json.h"
#include "Core/utils.h"
#include "Game/Tables/CharaTables.h"
#include "Palette/PaletteManager.h"

#include <algorithm>
#include <cstring>

namespace {

constexpr const char* kConfigFolder = "Config";
constexpr const char* kStoreFile = "Config\\PalettePacks.json";

std::vector<PaletteLocalPacks::Pack> g_packs;
bool g_loaded = false;

std::string Trim(const std::string& raw)
{
	const size_t first = raw.find_first_not_of(" \t\r\n");

	if (first == std::string::npos)
		return std::string();

	const size_t last = raw.find_last_not_of(" \t\r\n");
	return raw.substr(first, last - first + 1);
}

bool SameNoCase(const std::string& a, const std::string& b)
{
	return _stricmp(a.c_str(), b.c_str()) == 0;
}

bool SameItem(const PaletteLocalPacks::Item& a, int chara, const std::string& file)
{
	return a.chara == chara && SameNoCase(a.file, file);
}

int CharaFromName(const std::string& name)
{
	for (int chara = 0; chara < CharaTables::GetCharaCount(); ++chara)
	{
		if (SameNoCase(PaletteManager::GetCharaName(chara), name))
			return chara;
	}

	return -1;
}

bool ValidIndex(int index)
{
	return index >= 0 && index < static_cast<int>(g_packs.size());
}

void EnsureLoaded()
{
	if (!g_loaded)
		PaletteLocalPacks::Load();
}

void Save()
{
	std::string out = "{\"packs\":[";

	for (size_t i = 0; i < g_packs.size(); ++i)
	{
		if (i > 0)
			out.push_back(',');

		const PaletteLocalPacks::Pack& pack = g_packs[i];
		out += "{\"name\":" + Json::Quote(pack.name) + ",\"description\":" + Json::Quote(pack.description) +
			",\"items\":[";

		for (size_t k = 0; k < pack.items.size(); ++k)
		{
			if (k > 0)
				out.push_back(',');

			const PaletteLocalPacks::Item& item = pack.items[k];
			out += "{\"chara\":" + Json::Quote(PaletteManager::GetCharaName(item.chara)) + ",\"file\":" +
				Json::Quote(item.file) + "}";
		}

		out += "]}";
	}

	out += "]}";

	CreateDirectoryTree(GetModRootPath(kConfigFolder));
	WriteWholeFile(GetModRootPath(kStoreFile), std::vector<uint8_t>(out.begin(), out.end()));
}

void ReadPack(const Json::Value& value)
{
	if (!value.IsObject())
		return;

	const std::string name = Trim(value.MemberString("name"));

	if (name.empty())
		return;

	PaletteLocalPacks::Pack pack;
	pack.name = name;
	pack.description = Trim(value.MemberString("description"));

	const Json::Value* const items = value.Find("items");

	if (items != nullptr && items->IsArray())
	{
		for (size_t i = 0; i < items->Count(); ++i)
		{
			const Json::Value* const entry = items->At(i);

			if (entry == nullptr || !entry->IsObject())
				continue;

			const int chara = CharaFromName(entry->MemberString("chara"));
			const std::string file = entry->MemberString("file");

			if (chara < 0 || file.empty())
				continue;

			const bool duplicate = std::any_of(pack.items.begin(), pack.items.end(),
				[chara, &file](const PaletteLocalPacks::Item& existing) { return SameItem(existing, chara, file); });

			if (!duplicate)
				pack.items.push_back({ chara, file });
		}
	}

	g_packs.push_back(std::move(pack));
}

}

void PaletteLocalPacks::Load()
{
	g_loaded = true;
	g_packs.clear();

	std::vector<uint8_t> bytes;

	if (!ReadWholeFile(GetModRootPath(kStoreFile), bytes) || bytes.empty())
		return;

	Json::Value root;

	if (!Json::Parse(std::string(bytes.begin(), bytes.end()), root) || !root.IsObject())
		return;

	const Json::Value* const packs = root.Find("packs");

	if (packs == nullptr || !packs->IsArray())
		return;

	for (size_t i = 0; i < packs->Count(); ++i)
	{
		const Json::Value* const entry = packs->At(i);

		if (entry != nullptr)
			ReadPack(*entry);
	}
}

const std::vector<PaletteLocalPacks::Pack>& PaletteLocalPacks::All()
{
	EnsureLoaded();
	return g_packs;
}

int PaletteLocalPacks::Count()
{
	EnsureLoaded();
	return static_cast<int>(g_packs.size());
}

const PaletteLocalPacks::Pack* PaletteLocalPacks::At(int index)
{
	EnsureLoaded();
	return ValidIndex(index) ? &g_packs[index] : nullptr;
}

int PaletteLocalPacks::FindByName(const std::string& name)
{
	EnsureLoaded();
	const std::string cleaned = Trim(name);

	for (size_t i = 0; i < g_packs.size(); ++i)
	{
		if (SameNoCase(g_packs[i].name, cleaned))
			return static_cast<int>(i);
	}

	return -1;
}

bool PaletteLocalPacks::Contains(int packIndex, int chara, const std::string& file)
{
	EnsureLoaded();

	if (!ValidIndex(packIndex))
		return false;

	const std::vector<Item>& items = g_packs[packIndex].items;
	return std::any_of(items.begin(), items.end(),
		[chara, &file](const Item& item) { return SameItem(item, chara, file); });
}

int PaletteLocalPacks::CountExisting(int packIndex, const std::vector<PaletteCatalog::Character>& characters)
{
	EnsureLoaded();

	if (!ValidIndex(packIndex))
		return 0;

	int count = 0;

	for (const PaletteCatalog::Character& character : characters)
	{
		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (Contains(packIndex, character.chara, palette.file))
				++count;
		}
	}

	return count;
}

int PaletteLocalPacks::CreateOrGet(const std::string& name, const std::string& description)
{
	EnsureLoaded();
	const std::string cleaned = Trim(name);

	if (cleaned.empty())
		return -1;

	const int existing = FindByName(cleaned);

	if (existing >= 0)
	{
		const std::string nextDescription = Trim(description);

		if (!nextDescription.empty() && g_packs[existing].description != nextDescription)
		{
			g_packs[existing].description = nextDescription;
			Save();
		}

		return existing;
	}

	g_packs.push_back({ cleaned, Trim(description), {} });
	Save();
	return static_cast<int>(g_packs.size()) - 1;
}

bool PaletteLocalPacks::SetDescription(int packIndex, const std::string& description)
{
	EnsureLoaded();

	if (!ValidIndex(packIndex))
		return false;

	const std::string cleaned = Trim(description);

	if (g_packs[packIndex].description == cleaned)
		return false;

	g_packs[packIndex].description = cleaned;
	Save();
	return true;
}

bool PaletteLocalPacks::AddItems(int packIndex, const std::vector<Item>& items)
{
	EnsureLoaded();

	if (!ValidIndex(packIndex))
		return false;

	bool changed = false;
	std::vector<Item>& target = g_packs[packIndex].items;

	for (const Item& item : items)
	{
		if (item.chara < 0 || item.file.empty())
			continue;

		const bool present = std::any_of(target.begin(), target.end(),
			[&item](const Item& existing) { return SameItem(existing, item.chara, item.file); });

		if (present)
			continue;

		target.push_back(item);
		changed = true;
	}

	if (changed)
		Save();

	return changed;
}

bool PaletteLocalPacks::RemoveItems(int packIndex, const std::vector<Item>& items)
{
	EnsureLoaded();

	if (!ValidIndex(packIndex))
		return false;

	std::vector<Item>& target = g_packs[packIndex].items;
	const size_t before = target.size();

	target.erase(std::remove_if(target.begin(), target.end(), [&items](const Item& existing)
	{
		return std::any_of(items.begin(), items.end(),
			[&existing](const Item& drop) { return SameItem(existing, drop.chara, drop.file); });
	}), target.end());

	if (target.size() == before)
		return false;

	Save();
	return true;
}

bool PaletteLocalPacks::ReplaceItems(int packIndex, const std::vector<Item>& items)
{
	EnsureLoaded();

	if (!ValidIndex(packIndex))
		return false;

	g_packs[packIndex].items.clear();

	for (const Item& item : items)
	{
		if (item.chara < 0 || item.file.empty())
			continue;

		const bool duplicate = std::any_of(g_packs[packIndex].items.begin(), g_packs[packIndex].items.end(),
			[&item](const Item& existing) { return SameItem(existing, item.chara, item.file); });

		if (!duplicate)
			g_packs[packIndex].items.push_back(item);
	}

	Save();
	return true;
}

bool PaletteLocalPacks::RemovePack(int packIndex)
{
	EnsureLoaded();

	if (!ValidIndex(packIndex))
		return false;

	g_packs.erase(g_packs.begin() + packIndex);
	Save();
	return true;
}

void PaletteLocalPacks::RemoveFileFromAll(int chara, const std::string& file)
{
	EnsureLoaded();
	bool changed = false;

	for (Pack& pack : g_packs)
	{
		const size_t before = pack.items.size();
		pack.items.erase(std::remove_if(pack.items.begin(), pack.items.end(),
			[chara, &file](const Item& item) { return SameItem(item, chara, file); }), pack.items.end());
		changed = changed || pack.items.size() != before;
	}

	if (changed)
		Save();
}
