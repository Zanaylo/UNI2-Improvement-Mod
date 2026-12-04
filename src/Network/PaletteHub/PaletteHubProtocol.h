#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace PaletteHubProtocol
{
	constexpr size_t kPackBatch = 10;
	constexpr size_t kMaxPackPalettes = 500;

	struct Item
	{
		std::string id;
		std::string chara;
		std::string name;
		std::string description;
		std::string author;
		std::string authorId;
		std::string credit;
		std::string packId;
		std::string packName;
		uint64_t downloads = 0;
		uint64_t created = 0;
		uint64_t reports = 0;
		bool hidden = false;
		std::vector<uint8_t> file;
		std::vector<uint8_t> companion;
	};

	struct Page
	{
		std::vector<Item> items;
		bool more = false;
	};

	struct Pack
	{
		std::string id;
		std::string name;
		std::string description;
		std::string author;
		std::string authorId;
		uint64_t paletteCount = 0;
		uint64_t downloads = 0;
		uint64_t created = 0;
		std::string coverChara;
		std::vector<uint8_t> coverFile;
	};

	struct PackPage
	{
		std::vector<Pack> packs;
		bool more = false;
	};

	struct PackCharacter
	{
		std::string chara;
		uint64_t count = 0;
	};

	struct PackDetail
	{
		Pack pack;
		std::vector<PackCharacter> characters;
	};

	struct AddResult
	{
		uint64_t added = 0;
		uint64_t skipped = 0;
		uint64_t paletteCount = 0;
	};

	struct Upload
	{
		std::string chara;
		std::string name;
		std::vector<uint8_t> file;
		std::vector<uint8_t> companion;
		std::string credit;
	};

	struct Quota
	{
		uint64_t palettesLeft = 0;
		uint64_t palettesLimit = 0;
		uint64_t packsLeft = 0;
		uint64_t packsLimit = 0;
	};

	struct Session
	{
		std::string token;
		std::string steamId;
		std::string name;
		bool admin = false;
		uint64_t expires = 0;
	};

	struct Error
	{
		std::string code;
		std::string message;
	};

	bool ParsePage(const std::string& body, Page& out);
	bool ParseItem(const std::string& body, Item& out);
	bool ParsePackPage(const std::string& body, PackPage& out);
	bool ParsePack(const std::string& body, Pack& out);
	bool ParsePackDetail(const std::string& body, PackDetail& out);
	bool ParseAddResult(const std::string& body, AddResult& out);
	bool ParseSession(const std::string& body, Session& out);
	bool ParseDownload(const std::string& body, uint64_t& outDownloads);
	bool ParseQuota(const std::string& body, Quota& out);
	Error ErrorOf(int status, const std::string& body);

	std::string SessionBody(const std::vector<uint8_t>& ticket, const std::string& adminKey);
	std::string AdminKeyFrom(const std::vector<uint8_t>& file);
	std::string PublishBody(const Upload& upload);
	std::string CreatePackBody(const std::string& name, const std::string& description);
	std::string AddToPackBody(const std::vector<Upload>& uploads);

	std::vector<std::pair<size_t, size_t>> Batches(size_t count);

	std::string NewestPath(const std::string& chara, const std::string& query, int page,
		const std::string& authorId = "");
	std::string PopularPath(const std::string& chara);
	std::string ItemPath(const std::string& id);
	std::string DownloadPath(const std::string& id);
	std::string ReportPath(const std::string& id);
	std::string ReportedPath(int page);
	std::string RestorePath(const std::string& id);

	std::string PacksPath(const std::string& query, bool popular, int page);
	std::string PackPath(const std::string& id);
	std::string PackPalettesPath(const std::string& id, const std::string& chara, int page);
	std::string PackAddPath(const std::string& id);
	std::string PackDownloadPath(const std::string& id);
}
