#pragma once

#include "Network/PaletteHub/PaletteHubProtocol.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace PaletteHubFiles
{
	using Exists = std::function<bool(const std::string& file)>;

	enum class SaveResult
	{
		Saved,
		AlreadyHave,
		Failed,
	};

	class LocalCopies
	{
	public:
		bool Find(const std::string& folder, const std::vector<uint8_t>& file, std::string& outName);
		void Add(const std::string& folder, const std::string& name, const std::vector<uint8_t>& file);

	private:
		using Shelf = std::vector<std::pair<std::string, std::vector<uint8_t>>>;

		Shelf& ShelfOf(const std::string& folder);

		std::map<std::string, Shelf> m_folders;
	};

	std::string FileNameFor(const std::string& paletteName, const Exists& exists);

	SaveResult Save(const std::string& folder, const PaletteHubProtocol::Item& item, LocalCopies& copies,
		std::string& outFile);
}
