#include "Network/PaletteHub/PaletteHubSession.h"

#include "Core/FileSystem.h"
#include "Core/logger.h"
#include "Core/utils.h"

#include <Windows.h>

#include <ctime>
#include <mutex>

namespace {

constexpr int kSignInAttempts = 3;
constexpr DWORD kTicketSettleMs = 1500;
constexpr uint64_t kRenewMarginSeconds = 60 * 60;
constexpr const char* kSteamRejected = "steam_rejected";
constexpr const char* kAdminKeyFile = "PaletteAdmin.key";
constexpr const char* kOfficialOrigin = "https://palettes.primozanaylo.dev";

std::mutex g_lock;
PaletteHubProtocol::Session g_session;
std::string g_sessionUrl;
PaletteHubProtocol::Quota g_quota;
bool g_quotaKnown = false;

void Scrub(std::string& value)
{
	if (!value.empty())
		SecureZeroMemory(&value[0], value.size());

	value.clear();
}

uint64_t Now()
{
	const __time64_t now = _time64(nullptr);
	return now > 0 ? static_cast<uint64_t>(now) : 0;
}

bool IsOfficialServer(const std::string& baseUrl)
{
	return _stricmp(baseUrl.c_str(), kOfficialOrigin) == 0;
}

std::string ReadAdminKey()
{
	std::vector<uint8_t> file;

	if (!ReadWholeFile(GetModRootPath(kAdminKeyFile), file))
		return std::string();

	return PaletteHubProtocol::AdminKeyFrom(file);
}

}

bool PaletteHubSession::IsValid()
{
	std::lock_guard<std::mutex> guard(g_lock);
	return !g_session.token.empty() && g_session.expires > Now() + kRenewMarginSeconds;
}

PaletteHubProtocol::Session PaletteHubSession::Current()
{
	std::lock_guard<std::mutex> guard(g_lock);
	return g_session;
}

void PaletteHubSession::Forget()
{
	std::lock_guard<std::mutex> guard(g_lock);
	Scrub(g_session.token);
	g_session = PaletteHubProtocol::Session();
	g_sessionUrl.clear();
	g_quotaKnown = false;
}

bool PaletteHubSession::HasAdminKey()
{
	return !ReadAdminKey().empty();
}

void PaletteHubSession::RefreshQuota(const PaletteHubClient& client, const std::string& token)
{
	PaletteHubProtocol::Quota quota;
	PaletteHubProtocol::Error error;

	if (token.empty() || !client.Quota(token, quota, error))
		return;

	std::lock_guard<std::mutex> guard(g_lock);
	g_quota = quota;
	g_quotaKnown = true;
}

bool PaletteHubSession::Quota(PaletteHubProtocol::Quota& out)
{
	std::lock_guard<std::mutex> guard(g_lock);
	out = g_quota;
	return g_quotaKnown;
}

bool PaletteHubSession::SignIn(const PaletteHubClient& client, const std::vector<uint8_t>& ticket,
	PaletteHubProtocol::Error& outError)
{
	std::string adminKey = IsOfficialServer(client.BaseUrl()) ? ReadAdminKey() : std::string();

	for (int attempt = 1; attempt <= kSignInAttempts; ++attempt)
	{
		PaletteHubProtocol::Session session;

		if (client.SignIn(ticket, adminKey, session, outError))
		{
			Scrub(adminKey);
			LOG("palette hub: signed in as %s on attempt %d", session.steamId.c_str(), attempt);

			std::lock_guard<std::mutex> guard(g_lock);
			Scrub(g_session.token);
			g_session = session;
			g_sessionUrl = client.BaseUrl();
			return true;
		}

		if (outError.code != kSteamRejected || attempt == kSignInAttempts)
		{
			Scrub(adminKey);
			return false;
		}

		// Steamworks docs: the Web API can refuse a session ticket until its GetAuthSessionTicketResponse_t arrives.
		Sleep(kTicketSettleMs);
	}

	Scrub(adminKey);
	return false;
}

bool PaletteHubSession::Ensure(const PaletteHubClient& client, const std::vector<uint8_t>& ticket,
	std::string& outToken, PaletteHubProtocol::Error& outError)
{
	outToken.clear();

	bool originMismatch = false;
	{
		std::lock_guard<std::mutex> guard(g_lock);
		originMismatch = !g_sessionUrl.empty() && _stricmp(g_sessionUrl.c_str(), client.BaseUrl().c_str()) != 0;
	}

	if (originMismatch)
		Forget();

	if (!ticket.empty() && !SignIn(client, ticket, outError))
		return false;

	std::lock_guard<std::mutex> guard(g_lock);

	if (_stricmp(g_sessionUrl.c_str(), client.BaseUrl().c_str()) != 0)
		return false;

	outToken = g_session.token;
	return !outToken.empty();
}
