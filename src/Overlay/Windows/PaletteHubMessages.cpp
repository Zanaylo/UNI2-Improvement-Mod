#include "Overlay/Windows/PaletteHubMessages.h"

#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"
#include "Network/PaletteHub/PaletteHubSession.h"

namespace {

struct Message
{
	const char* code;
	const char* english;
};

const Message kMessages[] = {
	{ "network", TrKey("The palette server could not be reached. Check your connection.") },
	{ PaletteHubMessages::kUnauthorized, TrKey("Steam did not accept the sign-in. Try again.") },
	{ "steam_rejected", TrKey("Steam did not accept the sign-in. Try again.") },
	{ PaletteHubMessages::kDuplicate, TrKey("This palette is already online.") },
	{ "rate_limited", TrKey("You published too much today. Try again tomorrow.") },
	{ "invalid_palette", TrKey("This file cannot be published. Save it again in the editor.") },
	{ "forbidden", TrKey("Only the author can do that.") },
	{ "not_found", TrKey("This is no longer online.") },
	{ "pack_full", TrKey("A pack holds up to 500 palettes. Pick fewer characters.") },
	{ PaletteHubMessages::kUnreadable, TrKey("The palette file could not be read.") },
	{ PaletteHubMessages::kUnwritable, TrKey("The palette could not be saved to your palettes folder.") },
};

}

const char* PaletteHubMessages::Describe(const PaletteHubProtocol::Error& error)
{
	for (const Message& message : kMessages)
	{
		if (error.code == message.code)
			return Tr(message.english);
	}

	return Tr("The palette server failed. Try again later.");
}

const char* PaletteHubMessages::NoSteam()
{
	return Tr("Steam is not available. Open Steam and try again.");
}

std::string PaletteHubMessages::QuotaText()
{
	PaletteHubProtocol::Quota quota;

	if (!PaletteHubSession::Quota(quota))
		return std::string();

	return TrFormat("You can still publish %d single palette(s) and %d pack(s) in these 24 hours.",
		static_cast<int>(quota.palettesLeft), static_cast<int>(quota.packsLeft));
}
