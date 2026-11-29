#include "Network/PaletteHub/PaletteHubSession.h"

#include "Core/logger.h"

#include <Windows.h>

#include <ctime>
#include <mutex>

namespace {

constexpr int kSignInAttempts = 3;
constexpr DWORD kTicketSettleMs = 1500;
constexpr uint64_t kRenewMarginSeconds = 60 * 60;
constexpr const char* kSteamRejected = "steam_rejected";

std::mutex g_lock;
PaletteHubProtocol::Session g_session;
PaletteHubProtocol::Quota g_quota;
bool g_quotaKnown = false;

uint64_t Now()
{
	return static_cast<uint64_t>(_time64(nullptr));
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
	g_session = PaletteHubProtocol::Session();
	g_quotaKnown = false;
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
	for (int attempt = 1; attempt <= kSignInAttempts; ++attempt)
	{
		PaletteHubProtocol::Session session;

		if (client.SignIn(ticket, session, outError))
		{
			LOG("palette hub: signed in as %s on attempt %d", session.steamId.c_str(), attempt);

			std::lock_guard<std::mutex> guard(g_lock);
			g_session = session;
			return true;
		}

		if (outError.code != kSteamRejected || attempt == kSignInAttempts)
			return false;

		// Steamworks docs: the Web API can refuse a session ticket until its GetAuthSessionTicketResponse_t arrives.
		Sleep(kTicketSettleMs);
	}

	return false;
}

bool PaletteHubSession::Ensure(const PaletteHubClient& client, const std::vector<uint8_t>& ticket,
	std::string& outToken, PaletteHubProtocol::Error& outError)
{
	outToken.clear();

	if (!ticket.empty() && !SignIn(client, ticket, outError))
		return false;

	outToken = Current().token;
	return !outToken.empty();
}
