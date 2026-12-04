#pragma once

#include "Network/PaletteHub/PaletteHubClient.h"
#include "Network/PaletteHub/PaletteHubProtocol.h"

#include <cstdint>
#include <vector>

namespace PaletteHubSession
{
	bool IsValid();
	PaletteHubProtocol::Session Current();
	void Forget();
	bool HasAdminKey();

	bool SignIn(const PaletteHubClient& client, const std::vector<uint8_t>& ticket, PaletteHubProtocol::Error& outError);
	bool Ensure(const PaletteHubClient& client, const std::vector<uint8_t>& ticket, std::string& outToken,
		PaletteHubProtocol::Error& outError);

	void RefreshQuota(const PaletteHubClient& client, const std::string& token);
	bool Quota(PaletteHubProtocol::Quota& out);
}
