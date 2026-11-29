#pragma once

#include "Network/PaletteHub/PaletteHubProtocol.h"

#include <string>

namespace PaletteHubMessages
{
	constexpr const char* kUnauthorized = "unauthorized";
	constexpr const char* kUnreadable = "unreadable";
	constexpr const char* kUnwritable = "unwritable";
	constexpr const char* kDuplicate = "duplicate";

	const char* Describe(const PaletteHubProtocol::Error& error);
	const char* NoSteam();
	std::string QuotaText();
}
