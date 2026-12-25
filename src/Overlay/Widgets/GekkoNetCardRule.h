#pragma once

#include "Addons/AddonUpdateCheck.h"

namespace GekkoNetCardRule
{
	enum class Phase
	{
		NotInstalled,
		Installing,
		InstallFailed,
		InstalledNeedsRestart,
		UpToDate,
		UpdateAvailable,
		Updating,
		UpdateFailed,
		UpdatedNeedsRestart
	};

	Phase Judge(bool loaded, AddonUpdateCheck::InstallState install, AddonUpdateCheck::UpdateState update);

	bool IsLit(Phase phase);
	bool OffersUpdate(Phase phase);
}
