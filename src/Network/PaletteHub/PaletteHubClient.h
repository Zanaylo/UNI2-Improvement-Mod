#pragma once

#include "Network/PaletteHub/PaletteHubProtocol.h"

#include <cstdint>
#include <string>
#include <vector>

class PaletteHubClient
{
public:
	explicit PaletteHubClient(std::string baseUrl);

	const std::string& BaseUrl() const { return m_baseUrl; }

	bool SignIn(const std::vector<uint8_t>& ticket, const std::string& adminKey, PaletteHubProtocol::Session& out,
		PaletteHubProtocol::Error& outError) const;

	bool Newest(const std::string& chara, const std::string& query, int page, PaletteHubProtocol::Page& out,
		PaletteHubProtocol::Error& outError, const std::string& authorId = "") const;
	bool Popular(const std::string& chara, PaletteHubProtocol::Page& out, PaletteHubProtocol::Error& outError) const;

	bool Publish(const std::string& token, const PaletteHubProtocol::Upload& upload, PaletteHubProtocol::Item& out,
		PaletteHubProtocol::Error& outError) const;
	bool Update(const std::string& token, const std::string& id, const PaletteHubProtocol::Upload& upload,
		PaletteHubProtocol::Item& out, PaletteHubProtocol::Error& outError) const;
	bool CountDownload(const std::string& token, const std::string& id, uint64_t& outDownloads,
		PaletteHubProtocol::Error& outError) const;
	bool Remove(const std::string& token, const std::string& id, PaletteHubProtocol::Error& outError) const;
	bool Report(const std::string& token, const std::string& id, PaletteHubProtocol::Error& outError) const;
	bool Reported(const std::string& token, int page, PaletteHubProtocol::Page& out,
		PaletteHubProtocol::Error& outError) const;
	bool Restore(const std::string& token, const std::string& id, PaletteHubProtocol::Error& outError) const;

	bool CreatePack(const std::string& token, const std::string& name, const std::string& description,
		PaletteHubProtocol::Pack& out, PaletteHubProtocol::Error& outError) const;
	bool AddToPack(const std::string& token, const std::string& id, const std::vector<PaletteHubProtocol::Upload>& uploads,
		PaletteHubProtocol::AddResult& out, PaletteHubProtocol::Error& outError) const;
	bool Packs(const std::string& query, bool popular, int page, PaletteHubProtocol::PackPage& out,
		PaletteHubProtocol::Error& outError) const;
	bool Pack(const std::string& id, PaletteHubProtocol::PackDetail& out, PaletteHubProtocol::Error& outError) const;
	bool PackPalettes(const std::string& id, const std::string& chara, int page, PaletteHubProtocol::Page& out,
		PaletteHubProtocol::Error& outError) const;
	bool CountPackDownload(const std::string& token, const std::string& id, uint64_t& outDownloads,
		PaletteHubProtocol::Error& outError) const;
	bool RemovePack(const std::string& token, const std::string& id, PaletteHubProtocol::Error& outError) const;
	bool Quota(const std::string& token, PaletteHubProtocol::Quota& out, PaletteHubProtocol::Error& outError) const;

private:
	bool Count(const std::string& token, const std::string& path, uint64_t& outDownloads,
		PaletteHubProtocol::Error& outError) const;
	bool Call(const char* method, const std::string& path, const std::string& token, const std::string& body,
		std::string& outAnswer, PaletteHubProtocol::Error& outError) const;

	std::string m_baseUrl;
};
