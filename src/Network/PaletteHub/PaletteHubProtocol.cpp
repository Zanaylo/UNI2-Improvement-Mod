#include "Network/PaletteHub/PaletteHubProtocol.h"

#include "Core/Formats/Base64.h"
#include "Core/Formats/Hex.h"
#include "Core/Formats/Json.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace {

constexpr const char* kHexDigits = "0123456789abcdef";

bool ReadObject(const std::string& body, Json::Value& out)
{
	return Json::Parse(body, out) && out.IsObject();
}

bool ReadBytes(const Json::Value& item, const char* key, std::vector<uint8_t>& out)
{
	out.clear();

	const std::string text = item.MemberString(key);
	return !text.empty() && Base64::Decode(text, out) && !out.empty();
}

bool SafeId(const std::string& id)
{
	if (id.empty() || id == "." || id == "..")
		return false;

	return id.find('/') == std::string::npos && id.find('\\') == std::string::npos;
}

bool ValidBearerToken(const std::string& token)
{
	if (token.empty())
		return false;

	for (const char c : token)
	{
		const unsigned char u = static_cast<unsigned char>(c);

		if (u <= 0x20 || u >= 0x7f)
			return false;
	}

	return true;
}

bool ReadItem(const Json::Value& value, PaletteHubProtocol::Item& out)
{
	if (!value.IsObject())
		return false;

	out = PaletteHubProtocol::Item();
	out.id = value.MemberString("id");

	if (!SafeId(out.id) || !ReadBytes(value, "file", out.file))
		return false;

	ReadBytes(value, "companion", out.companion);

	out.chara = value.MemberString("chara");
	out.name = value.MemberString("name");
	out.description = value.MemberString("description");
	out.author = value.MemberString("author");
	out.authorId = value.MemberString("authorId");
	out.credit = value.MemberString("credit");
	out.packId = value.MemberString("packId");
	out.packName = value.MemberString("packName");
	out.downloads = value.MemberUnsigned("downloads");
	out.created = value.MemberUnsigned("created");
	out.reports = value.MemberUnsigned("reports");
	out.hidden = value.MemberBool("hidden");
	return true;
}

bool ReadPack(const Json::Value& value, PaletteHubProtocol::Pack& out)
{
	if (!value.IsObject())
		return false;

	out = PaletteHubProtocol::Pack();
	out.id = value.MemberString("id");

	if (!SafeId(out.id))
		return false;

	out.name = value.MemberString("name");
	out.description = value.MemberString("description");
	out.author = value.MemberString("author");
	out.authorId = value.MemberString("authorId");
	out.paletteCount = value.MemberUnsigned("paletteCount");
	out.downloads = value.MemberUnsigned("downloads");
	out.created = value.MemberUnsigned("created");

	const Json::Value* const cover = value.Find("cover");

	if (cover != nullptr && cover->IsObject() && ReadBytes(*cover, "file", out.coverFile))
		out.coverChara = cover->MemberString("chara");

	return true;
}

template <typename T, typename Reader>
bool ReadList(const Json::Value& root, const char* key, std::vector<T>& out, Reader read)
{
	const Json::Value* const list = root.Find(key);

	if (list == nullptr || !list->IsArray())
		return false;

	for (size_t i = 0; i < list->Count(); ++i)
	{
		T entry;

		if (read(*list->At(i), entry))
			out.push_back(std::move(entry));
	}

	return true;
}

std::string UrlEncode(const std::string& text)
{
	std::string out;

	for (const char raw : text)
	{
		const unsigned char c = static_cast<unsigned char>(raw);

		if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
		{
			out.push_back(raw);
			continue;
		}

		out.push_back('%');
		out.push_back(static_cast<char>(toupper(kHexDigits[c >> 4])));
		out.push_back(static_cast<char>(toupper(kHexDigits[c & 0x0f])));
	}

	return out;
}

std::string UploadFields(const PaletteHubProtocol::Upload& upload)
{
	std::string fields = "\"chara\":" + Json::Quote(upload.chara) + ",\"name\":" + Json::Quote(upload.name) +
		",\"credit\":" + Json::Quote(upload.credit) + ",\"file\":" + Json::Quote(Base64::Encode(upload.file));

	if (!upload.companion.empty())
		fields += ",\"companion\":" + Json::Quote(Base64::Encode(upload.companion));

	return fields;
}

}

bool PaletteHubProtocol::ParsePage(const std::string& body, Page& out)
{
	out = Page();

	Json::Value root;

	if (!ReadObject(body, root) || !ReadList(root, "items", out.items, ReadItem))
		return false;

	out.more = root.MemberBool("more");
	return true;
}

bool PaletteHubProtocol::ParseItem(const std::string& body, Item& out)
{
	Json::Value root;

	if (!ReadObject(body, root))
		return false;

	const Json::Value* const item = root.Find("item");
	return item != nullptr && ReadItem(*item, out);
}

bool PaletteHubProtocol::ParsePackPage(const std::string& body, PackPage& out)
{
	out = PackPage();

	Json::Value root;

	if (!ReadObject(body, root) || !ReadList(root, "items", out.packs, ReadPack))
		return false;

	out.more = root.MemberBool("more");
	return true;
}

bool PaletteHubProtocol::ParsePack(const std::string& body, Pack& out)
{
	Json::Value root;

	if (!ReadObject(body, root))
		return false;

	const Json::Value* const pack = root.Find("pack");
	return pack != nullptr && ReadPack(*pack, out);
}

bool PaletteHubProtocol::ParsePackDetail(const std::string& body, PackDetail& out)
{
	out = PackDetail();

	Json::Value root;

	if (!ReadObject(body, root))
		return false;

	const Json::Value* const pack = root.Find("pack");

	if (pack == nullptr || !ReadPack(*pack, out.pack))
		return false;

	return ReadList(root, "characters", out.characters, [](const Json::Value& value, PackCharacter& entry)
	{
		entry.chara = value.MemberString("chara");
		entry.count = value.MemberUnsigned("count");
		return !entry.chara.empty();
	});
}

bool PaletteHubProtocol::ParseAddResult(const std::string& body, AddResult& out)
{
	out = AddResult();

	Json::Value root;

	if (!ReadObject(body, root) || root.Find("added") == nullptr)
		return false;

	const Json::Value* const skipped = root.Find("skipped");

	out.added = root.MemberUnsigned("added");
	out.skipped = skipped != nullptr && skipped->IsArray() ? skipped->Count() : 0;
	out.paletteCount = root.MemberUnsigned("paletteCount");
	return true;
}

bool PaletteHubProtocol::ParseSession(const std::string& body, Session& out)
{
	out = Session();

	Json::Value root;

	if (!ReadObject(body, root))
		return false;

	out.token = root.MemberString("token");
	out.steamId = root.MemberString("steamId");
	out.name = root.MemberString("name");
	out.admin = root.MemberBool("admin");
	out.expires = root.MemberUnsigned("expires");
	return ValidBearerToken(out.token);
}

bool PaletteHubProtocol::ParseDownload(const std::string& body, uint64_t& outDownloads)
{
	Json::Value root;

	if (!ReadObject(body, root) || root.Find("downloads") == nullptr)
		return false;

	outDownloads = root.MemberUnsigned("downloads");
	return true;
}

bool PaletteHubProtocol::ParseQuota(const std::string& body, Quota& out)
{
	out = Quota();

	Json::Value root;

	if (!ReadObject(body, root))
		return false;

	const Json::Value* const palettes = root.Find("palettes");
	const Json::Value* const packs = root.Find("packs");

	if (palettes == nullptr || packs == nullptr || palettes->Find("limit") == nullptr || packs->Find("limit") == nullptr)
		return false;

	out.palettesLeft = palettes->MemberUnsigned("left");
	out.palettesLimit = palettes->MemberUnsigned("limit");
	out.packsLeft = packs->MemberUnsigned("left");
	out.packsLimit = packs->MemberUnsigned("limit");
	return true;
}

PaletteHubProtocol::Error PaletteHubProtocol::ErrorOf(int status, const std::string& body)
{
	Error error;
	Json::Value root;

	if (ReadObject(body, root))
	{
		error.code = root.MemberString("error");
		error.message = root.MemberString("message");
	}

	if (error.message.empty())
	{
		char text[32] = {};
		snprintf(text, sizeof(text), "HTTP %d", status);
		error.message = text;
	}

	return error;
}

std::string PaletteHubProtocol::SessionBody(const std::vector<uint8_t>& ticket, const std::string& adminKey)
{
	const std::string fields = "\"ticket\":" + Json::Quote(Hex::Encode(ticket));

	if (adminKey.empty())
		return "{" + fields + "}";

	return "{" + fields + ",\"adminKey\":" + Json::Quote(adminKey) + "}";
}

std::string PaletteHubProtocol::AdminKeyFrom(const std::vector<uint8_t>& file)
{
	const std::string text(file.begin(), file.end());
	const char* const kBlanks = " \t\r\n";
	const size_t first = text.find_first_not_of(kBlanks);

	if (first == std::string::npos)
		return std::string();

	return text.substr(first, text.find_last_not_of(kBlanks) - first + 1);
}

std::string PaletteHubProtocol::PublishBody(const Upload& upload)
{
	return "{" + UploadFields(upload) + "}";
}

std::string PaletteHubProtocol::CreatePackBody(const std::string& name, const std::string& description)
{
	return "{\"name\":" + Json::Quote(name) + ",\"description\":" + Json::Quote(description) + "}";
}

std::string PaletteHubProtocol::AddToPackBody(const std::vector<Upload>& uploads)
{
	std::string body = "{\"items\":[";

	for (size_t i = 0; i < uploads.size(); ++i)
	{
		if (i > 0)
			body.push_back(',');

		body += "{" + UploadFields(uploads[i]) + "}";
	}

	return body + "]}";
}

std::vector<std::pair<size_t, size_t>> PaletteHubProtocol::Batches(size_t count)
{
	std::vector<std::pair<size_t, size_t>> batches;

	for (size_t first = 0; first < count; first += kPackBatch)
		batches.emplace_back(first, (std::min)(first + kPackBatch, count));

	return batches;
}

std::string PaletteHubProtocol::NewestPath(const std::string& chara, const std::string& query, int page,
	const std::string& authorId)
{
	std::string path = "/v1/palettes?";

	if (!chara.empty())
		path += "chara=" + UrlEncode(chara) + "&";

	path += "page=" + std::to_string(page);

	if (!query.empty())
		path += "&q=" + UrlEncode(query);

	if (!authorId.empty())
		path += "&author=" + UrlEncode(authorId);

	return path;
}

std::string PaletteHubProtocol::PopularPath(const std::string& chara)
{
	return chara.empty() ? "/v1/popular" : "/v1/popular?chara=" + UrlEncode(chara);
}

std::string PaletteHubProtocol::ItemPath(const std::string& id)
{
	return "/v1/palettes/" + UrlEncode(id);
}

std::string PaletteHubProtocol::DownloadPath(const std::string& id)
{
	return ItemPath(id) + "/download";
}

std::string PaletteHubProtocol::ReportPath(const std::string& id)
{
	return ItemPath(id) + "/report";
}

std::string PaletteHubProtocol::ReportedPath(int page)
{
	return "/v1/reports?page=" + std::to_string(page);
}

std::string PaletteHubProtocol::RestorePath(const std::string& id)
{
	return ItemPath(id) + "/restore";
}

std::string PaletteHubProtocol::PacksPath(const std::string& query, bool popular, int page)
{
	std::string path = std::string("/v1/packs?sort=") + (popular ? "popular" : "new") + "&page=" + std::to_string(page);

	if (!query.empty())
		path += "&q=" + UrlEncode(query);

	return path;
}

std::string PaletteHubProtocol::PackPath(const std::string& id)
{
	return "/v1/packs/" + UrlEncode(id);
}

std::string PaletteHubProtocol::PackPalettesPath(const std::string& id, const std::string& chara, int page)
{
	std::string path = PackAddPath(id) + "?page=" + std::to_string(page);

	if (!chara.empty())
		path += "&chara=" + UrlEncode(chara);

	return path;
}

std::string PaletteHubProtocol::PackAddPath(const std::string& id)
{
	return PackPath(id) + "/palettes";
}

std::string PaletteHubProtocol::PackDownloadPath(const std::string& id)
{
	return PackPath(id) + "/download";
}
