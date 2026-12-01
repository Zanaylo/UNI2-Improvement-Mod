#pragma once

#include "Palette/PaletteCatalog.h"

#include <string>
#include <vector>

namespace PaletteLocalPacks
{
	struct Item
	{
		int chara = -1;
		std::string file;
	};

	struct Pack
	{
		std::string name;
		std::string description;
		std::vector<Item> items;
	};

	void Load();
	const std::vector<Pack>& All();
	int Count();
	const Pack* At(int index);
	int FindByName(const std::string& name);

	bool Contains(int packIndex, int chara, const std::string& file);
	int CountExisting(int packIndex, const std::vector<PaletteCatalog::Character>& characters);

	int CreateOrGet(const std::string& name, const std::string& description = std::string());
	bool SetDescription(int packIndex, const std::string& description);
	bool AddItems(int packIndex, const std::vector<Item>& items);
	bool RemoveItems(int packIndex, const std::vector<Item>& items);
	bool ReplaceItems(int packIndex, const std::vector<Item>& items);
	bool RemovePack(int packIndex);
	void RemoveFileFromAll(int chara, const std::string& file);
}
