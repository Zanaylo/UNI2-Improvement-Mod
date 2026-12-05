#pragma once

#include "Web/GitHubRelease.h"

#include <string>
#include <vector>

namespace UpdateCheck
{
	struct State
	{
		bool enabled = false;
		bool checking = false;
		bool answered = false;
		bool newer = false;
		std::string latest;
		std::string page;
	};

	void Start();

	void Refresh();

	bool IsChecking();

	bool HasNewer();

	bool HasAnswer();

	const char* GetLatestVersion();
	const char* GetReleaseUrl();
	const char* GetStatusText();

	std::vector<GitHubRelease::Release> GetNewerReleases();
	long Revision();

	void Dismiss();
	bool WasDismissed();

	void SkipLatest();
	bool IsLatestSkipped();

	State Snapshot();
}
