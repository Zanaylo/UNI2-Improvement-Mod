#pragma once

#include <string>

namespace AddonUpdateCheck
{
	enum class InstallState
	{
		Idle,
		Working,
		Installed,
		AwaitingReview,
		Failed
	};

	enum class UpdateState
	{
		None,
		Available,
		Working,
		Failed,
		Applied
	};

	void Install(const std::string& url);
	InstallState LastInstall();

	void Update(const std::string& id);
	UpdateState UpdateOf(const std::string& id);

	void Start();
	void CheckNow();
	void Shutdown();

	void OnFrame();
	void DrawOverlay();

	bool IsChecking();
	bool IsUpdating();
	bool HasUpdates();
	int UpdateCount();
	std::string GetStatusText();

	bool IsPopupOpen();
	void OpenPopup();
	void ClosePopup();
}
