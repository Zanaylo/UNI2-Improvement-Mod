#include "Overlay/Widgets/GekkoNetCardRule.h"

namespace {

using GekkoNetCardRule::Phase;
using AddonUpdateCheck::InstallState;
using AddonUpdateCheck::UpdateState;

Phase JudgeInstall(InstallState install)
{
	switch (install)
	{
	case InstallState::Working:
		return Phase::Installing;
	case InstallState::Failed:
		return Phase::InstallFailed;
	case InstallState::Installed:
		return Phase::InstalledNeedsRestart;
	default:
		return Phase::NotInstalled;
	}
}

Phase JudgeUpdate(UpdateState update)
{
	switch (update)
	{
	case UpdateState::Available:
		return Phase::UpdateAvailable;
	case UpdateState::Working:
		return Phase::Updating;
	case UpdateState::Failed:
		return Phase::UpdateFailed;
	case UpdateState::Applied:
		return Phase::UpdatedNeedsRestart;
	default:
		return Phase::UpToDate;
	}
}

}

Phase GekkoNetCardRule::Judge(bool loaded, InstallState install, UpdateState update)
{
	return loaded ? JudgeUpdate(update) : JudgeInstall(install);
}

bool GekkoNetCardRule::IsLit(Phase phase)
{
	return phase != Phase::UpToDate && phase != Phase::InstalledNeedsRestart && phase != Phase::UpdatedNeedsRestart;
}

bool GekkoNetCardRule::OffersUpdate(Phase phase)
{
	return phase == Phase::UpdateAvailable || phase == Phase::Updating || phase == Phase::UpdateFailed;
}
