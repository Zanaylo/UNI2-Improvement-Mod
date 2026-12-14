#include "Network/PaletteHub/PaletteHubClient.h"

#include "Core/logger.h"
#include "Web/HttpRequest.h"

#include <cstring>
#include <utility>

namespace {

constexpr int kFirstFailureStatus = 300;
constexpr const char* kNetworkError = "network";
constexpr const char* kBadAnswerError = "bad_answer";

bool BadAnswer(PaletteHubProtocol::Error& outError)
{
	outError.code = kBadAnswerError;
	outError.message = "The palette server sent an answer the mod cannot read.";
	return false;
}

}

PaletteHubClient::PaletteHubClient(std::string baseUrl)
	: m_baseUrl(std::move(baseUrl))
{
	while (!m_baseUrl.empty() && m_baseUrl.back() == '/')
		m_baseUrl.pop_back();
}

bool PaletteHubClient::Call(const char* method, const std::string& path, const std::string& token,
	const std::string& body, std::string& outAnswer, PaletteHubProtocol::Error& outError) const
{
	if (_strnicmp(m_baseUrl.c_str(), "https://", 8) != 0)
	{
		outError.code = kNetworkError;
		outError.message = "The palette server address must use https://.";
		return false;
	}

	HttpRequest::Request request;
	request.method = method;
	request.url = m_baseUrl + path;
	request.body = body;
	request.headers.push_back({ "Accept", "application/json" });

	if (!body.empty())
		request.headers.push_back({ "Content-Type", "application/json" });

	if (!token.empty())
		request.headers.push_back({ "Authorization", "Bearer " + token });

	HttpRequest::Response response;
	std::string error;

	if (!HttpRequest::Send(request, response, error))
	{
		LOG("palette hub: %s %s failed: %s", method, path.c_str(), error.c_str());
		outError.code = kNetworkError;
		outError.message = error;
		return false;
	}

	if (response.status >= kFirstFailureStatus || response.status == 0)
	{
		outError = PaletteHubProtocol::ErrorOf(response.status, response.body);
		LOG("palette hub: %s %s answered %d %s", method, path.c_str(), response.status, outError.code.c_str());
		return false;
	}

	outAnswer = std::move(response.body);
	return true;
}

bool PaletteHubClient::SignIn(const std::vector<uint8_t>& ticket, const std::string& adminKey,
	PaletteHubProtocol::Session& out, PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("POST", "/v1/session", "", PaletteHubProtocol::SessionBody(ticket, adminKey), answer, outError))
		return false;

	return PaletteHubProtocol::ParseSession(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::Newest(const std::string& chara, const std::string& query, int page,
	PaletteHubProtocol::Page& out, PaletteHubProtocol::Error& outError, const std::string& authorId) const
{
	std::string answer;

	if (!Call("GET", PaletteHubProtocol::NewestPath(chara, query, page, authorId), "", "", answer, outError))
		return false;

	return PaletteHubProtocol::ParsePage(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::Popular(const std::string& chara, PaletteHubProtocol::Page& out,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("GET", PaletteHubProtocol::PopularPath(chara), "", "", answer, outError))
		return false;

	return PaletteHubProtocol::ParsePage(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::Publish(const std::string& token, const PaletteHubProtocol::Upload& upload,
	PaletteHubProtocol::Item& out, PaletteHubProtocol::Error& outError) const
{
	std::string answer;
	const std::string body = PaletteHubProtocol::PublishBody(upload);

	if (!Call("POST", "/v1/palettes", token, body, answer, outError))
		return false;

	return PaletteHubProtocol::ParseItem(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::Update(const std::string& token, const std::string& id, const PaletteHubProtocol::Upload& upload,
	PaletteHubProtocol::Item& out, PaletteHubProtocol::Error& outError) const
{
	std::string answer;
	const std::string body = PaletteHubProtocol::PublishBody(upload);

	if (!Call("PUT", PaletteHubProtocol::ItemPath(id), token, body, answer, outError))
		return false;

	return PaletteHubProtocol::ParseItem(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::CountDownload(const std::string& token, const std::string& id, uint64_t& outDownloads,
	PaletteHubProtocol::Error& outError) const
{
	return Count(token, PaletteHubProtocol::DownloadPath(id), outDownloads, outError);
}

bool PaletteHubClient::Count(const std::string& token, const std::string& path, uint64_t& outDownloads,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("POST", path, token, "{}", answer, outError))
		return false;

	return PaletteHubProtocol::ParseDownload(answer, outDownloads) || BadAnswer(outError);
}

bool PaletteHubClient::Remove(const std::string& token, const std::string& id,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;
	return Call("DELETE", PaletteHubProtocol::ItemPath(id), token, "", answer, outError);
}

bool PaletteHubClient::Report(const std::string& token, const std::string& id,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;
	return Call("POST", PaletteHubProtocol::ReportPath(id), token, "{}", answer, outError);
}

bool PaletteHubClient::Reported(const std::string& token, int page, PaletteHubProtocol::Page& out,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("GET", PaletteHubProtocol::ReportedPath(page), token, "", answer, outError))
		return false;

	return PaletteHubProtocol::ParsePage(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::Restore(const std::string& token, const std::string& id,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;
	return Call("POST", PaletteHubProtocol::RestorePath(id), token, "{}", answer, outError);
}

bool PaletteHubClient::CreatePack(const std::string& token, const std::string& name, const std::string& description,
	PaletteHubProtocol::Pack& out, PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("POST", "/v1/packs", token, PaletteHubProtocol::CreatePackBody(name, description), answer, outError))
		return false;

	return PaletteHubProtocol::ParsePack(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::AddToPack(const std::string& token, const std::string& id,
	const std::vector<PaletteHubProtocol::Upload>& uploads, PaletteHubProtocol::AddResult& out,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;
	const std::string body = PaletteHubProtocol::AddToPackBody(uploads);

	if (!Call("POST", PaletteHubProtocol::PackAddPath(id), token, body, answer, outError))
		return false;

	return PaletteHubProtocol::ParseAddResult(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::Packs(const std::string& query, bool popular, int page, PaletteHubProtocol::PackPage& out,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("GET", PaletteHubProtocol::PacksPath(query, popular, page), "", "", answer, outError))
		return false;

	return PaletteHubProtocol::ParsePackPage(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::Pack(const std::string& id, PaletteHubProtocol::PackDetail& out,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("GET", PaletteHubProtocol::PackPath(id), "", "", answer, outError))
		return false;

	return PaletteHubProtocol::ParsePackDetail(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::PackPalettes(const std::string& id, const std::string& chara, int page,
	PaletteHubProtocol::Page& out, PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("GET", PaletteHubProtocol::PackPalettesPath(id, chara, page), "", "", answer, outError))
		return false;

	return PaletteHubProtocol::ParsePage(answer, out) || BadAnswer(outError);
}

bool PaletteHubClient::CountPackDownload(const std::string& token, const std::string& id, uint64_t& outDownloads,
	PaletteHubProtocol::Error& outError) const
{
	return Count(token, PaletteHubProtocol::PackDownloadPath(id), outDownloads, outError);
}

bool PaletteHubClient::RemovePack(const std::string& token, const std::string& id,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;
	return Call("DELETE", PaletteHubProtocol::PackPath(id), token, "", answer, outError);
}

bool PaletteHubClient::Quota(const std::string& token, PaletteHubProtocol::Quota& out,
	PaletteHubProtocol::Error& outError) const
{
	std::string answer;

	if (!Call("GET", "/v1/quota", token, "", answer, outError))
		return false;

	return PaletteHubProtocol::ParseQuota(answer, out) || BadAnswer(outError);
}
