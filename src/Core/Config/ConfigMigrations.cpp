#include "Core/Config/ConfigMigrations.h"

namespace {

using ConfigMigrations::Kind;
using ConfigMigrations::Step;

constexpr Step kSteps[] = {
	{ 2, Kind::Set, "Netplay", "Diagnostics", "0", nullptr, nullptr,
		"turned off, it reaches into the netcode and is a diagnostic, not a feature" },
	{ 3, Kind::Set, "Netplay", "RoomRosterFix", "0", nullptr, nullptr,
		"turned off, it writes into the game's room state" },
	{ 3, Kind::Set, "Netplay", "RepublishPingLocation", "0", nullptr, nullptr,
		"turned off, it writes into the game's room state" },
	{ 3, Kind::Remove, "Netplay", "SafeOnline", nullptr, nullptr, nullptr, "retired" },
	{ 3, Kind::Remove, "Netplay", "Diagnostics", nullptr, nullptr, nullptr, "retired" },
	{ 5, Kind::SetIfEmpty, "Keybinds", "RestartGame", "Ctrl+F5", nullptr, nullptr,
		"Ctrl+F5 restarts the game, as in MBTL IM" },
	{ 6, Kind::Remove, "Graphics", "UltrawideFov", nullptr, nullptr, nullptr,
		"retired, the ultrawide widen left the mod" },
	{ 6, Kind::Remove, "Graphics", "UltrawideWidth", nullptr, nullptr, nullptr,
		"retired, the ultrawide widen left the mod" },
	{ 6, Kind::Remove, "Graphics", "UltrawideHeight", nullptr, nullptr, nullptr,
		"retired, the ultrawide widen left the mod" },
	{ 6, Kind::Remove, "Subtitles", "DrawWithTheGame", nullptr, nullptr, nullptr,
		"retired, subtitles are always drawn the game's way" },
	{ 7, Kind::Set, "Netplay", "RoomRosterFix", "1", nullptr, nullptr,
		"enabled by default to remove disconnected ghost members" },
	{ 7, Kind::Set, "Netplay", "RepublishPingLocation", "1", nullptr, nullptr,
		"enabled by default to keep room ping accurate" },
	{ 7, Kind::Set, "Netplay", "TimeSyncTail", "0", nullptr, nullptr,
		"disabled by default to remove extra post-hold stalls" },
	{ 7, Kind::Set, "Netplay", "TimeSyncHalveGap", "1", nullptr, nullptr,
		"enabled by default to match stock GGPO pacing" },
	{ 7, Kind::Set, "Netplay", "SmoothRoundTrip", "1", nullptr, nullptr,
		"enabled by default to smooth jittery RTT reads" },
	{ 7, Kind::Set, "Netplay", "FastMatchConnect", "1", nullptr, nullptr,
		"enabled by default for faster pre-match connect and timeout fixes" },
	{ 7, Kind::Set, "Netplay", "StandbyLagFix", "1", nullptr, nullptr,
		"enabled by default to avoid training standby match-found hitches" },
	{ 7, Kind::Set, "Video", "Menu120Fps", "1", nullptr, nullptr,
		"enabled by default for 120 FPS menus and 60 FPS matches" },
	{ 9, Kind::Set, "Video", "TimerResolution", "1", nullptr, nullptr,
		"1 ms Windows timer keeps post-Present sleeps from stretching frames past 16.7 ms" },
	{ 9, Kind::Set, "Video", "PowerThrottlingOptOut", "1", nullptr, nullptr,
		"keeps Windows from parking the game thread on low-power cores mid-match" },
	{ 10, Kind::Remove, "Video", "Menu120Fps", nullptr, nullptr, nullptr,
		"retired, 120 fps menus caused game audio issues" },
	{ 10, Kind::Set, "Video", "SoundStatusCache", "0", nullptr, nullptr,
		"disabled by default, caused sound effects to cut out mid-play" },
	{ 12, Kind::Remove, "Debug", "Logging", nullptr, nullptr, nullptr, "retired, the log is always on" },
	{ 12, Kind::Remove, "Netplay", "NetLog", nullptr, nullptr, nullptr, "retired, the log is always on" },
	{ 12, Kind::Remove, "Netplay", "CaptureGgpoLog", nullptr, nullptr, nullptr, "retired, it no longer did anything" },
};

constexpr int Newest()
{
	int newest = 0;

	for (const Step& step : kSteps)
		newest = step.revision > newest ? step.revision : newest;

	return newest;
}

static_assert(Newest() == ConfigMigrations::kCurrent, "kCurrent is the newest revision in the table");

}

const Step* ConfigMigrations::Steps(size_t& outCount)
{
	outCount = sizeof(kSteps) / sizeof(kSteps[0]);
	return kSteps;
}
