#include "Network/StandbyRecoveryRule.h"

namespace StandbyRecoveryRule {

bool IsRecoverableDialog(uint32_t dialogId)
{
	switch (dialogId)
	{
	case kDialogRankedError:
	case kDialogLinkFailed:
	case kDialogRankedTimeoutA:
	case kDialogRankedTimeoutB:
	case kDialogUnknownError:
	case kDialogCasualError:
	case kDialogCasualTimeoutA:
	case kDialogCasualTimeoutB:
	case kDialogSearchError:
		return true;
	default:
		return false;
	}
}

const char* RejectReasonName(RejectReason reason)
{
	switch (reason)
	{
	case RejectReason::None: return "none";
	case RejectReason::Disabled: return "disabled";
	case RejectReason::NotInTrainingStandby: return "not in training standby";
	case RejectReason::FatalExitPending: return "exit already pending";
	case RejectReason::NetworkOffline: return "network offline";
	case RejectReason::NonRecoverableDialog: return "non-recoverable dialog";
	case RejectReason::UnexpectedState: return "unexpected standby state";
	case RejectReason::RetryLimitReached: return "retry budget exhausted";
	default: return "unknown";
	}
}

void Tracker::Prune(uint64_t nowMs)
{
	int kept = 0;

	for (int i = 0; i < m_retryCount; ++i)
	{
		if (nowMs >= m_retryTimes[i] && (nowMs - m_retryTimes[i]) < kWindowMs)
			m_retryTimes[kept++] = m_retryTimes[i];
	}

	m_retryCount = kept;
}

int Tracker::RetriesInWindow(uint64_t nowMs) const
{
	int count = 0;

	for (int i = 0; i < m_retryCount; ++i)
	{
		if (nowMs >= m_retryTimes[i] && (nowMs - m_retryTimes[i]) < kWindowMs)
			++count;
	}

	return count;
}

Decision Tracker::Evaluate(const Context& ctx, uint64_t nowMs)
{
	Prune(nowMs);

	Decision result = {};
	result.retriesInWindow = m_retryCount;

	if (!ctx.enabled)
	{
		result.rejectReason = RejectReason::Disabled;
		return result;
	}

	if (!ctx.inTrainingStandby)
	{
		result.rejectReason = RejectReason::NotInTrainingStandby;
		return result;
	}

	if (ctx.exitReason != 0)
	{
		result.rejectReason = RejectReason::FatalExitPending;
		return result;
	}

	if (ctx.networkOffline)
	{
		result.rejectReason = RejectReason::NetworkOffline;
		return result;
	}

	if (!IsRecoverableDialog(ctx.dialogId))
	{
		result.rejectReason = RejectReason::NonRecoverableDialog;
		return result;
	}

	if (ctx.standbyState != kStateActive && ctx.standbyState != kStateRestarting)
	{
		result.rejectReason = RejectReason::UnexpectedState;
		return result;
	}

	if (m_retryCount >= kMaxRetriesPerWindow)
	{
		result.rejectReason = RejectReason::RetryLimitReached;
		return result;
	}

	m_retryTimes[m_retryCount++] = nowMs;
	m_cooldownUntilMs = nowMs + kRetryCooldownMs;
	result.retriesInWindow = m_retryCount;
	result.action = (ctx.standbyState == kStateActive) ? Action::RestartFromActive : Action::ClearRestartError;
	return result;
}

bool Tracker::IsCoolingDown(uint64_t nowMs) const
{
	return m_cooldownUntilMs != 0 && nowMs < m_cooldownUntilMs;
}

void Tracker::ClearCooldown()
{
	m_cooldownUntilMs = 0;
}

void Tracker::Reset()
{
	m_retryCount = 0;
	m_cooldownUntilMs = 0;
}

}
