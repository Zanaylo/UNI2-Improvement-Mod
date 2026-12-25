#pragma once

#include <cstdint>

namespace StandbyRecoveryRule
{
	constexpr int32_t kStateActive = 2;
	constexpr int32_t kStateRestarting = 6;

	constexpr uint32_t kDialogRankedError = 0x12;
	constexpr uint32_t kDialogLinkFailed = 0x16;
	constexpr uint32_t kDialogRankedTimeoutA = 0x18;
	constexpr uint32_t kDialogRankedTimeoutB = 0x19;
	constexpr uint32_t kDialogUnknownError = 0x1a;
	constexpr uint32_t kDialogCasualError = 0xbb;
	constexpr uint32_t kDialogCasualTimeoutA = 0xbc;
	constexpr uint32_t kDialogCasualTimeoutB = 0xbd;
	constexpr uint32_t kDialogSearchError = 0xc1;

	constexpr int kMaxRetriesPerWindow = 5;
	constexpr uint64_t kWindowMs = 60000;
	constexpr uint64_t kRetryCooldownMs = 1500;

	enum class Action
	{
		PassThrough,
		RestartFromActive,
		ClearRestartError,
	};

	enum class RejectReason
	{
		None,
		Disabled,
		NotInTrainingStandby,
		FatalExitPending,
		NetworkOffline,
		NonRecoverableDialog,
		UnexpectedState,
		RetryLimitReached,
	};

	struct Context
	{
		bool enabled = false;
		bool inTrainingStandby = false;
		int32_t standbyState = 0;
		int32_t exitReason = 0;
		bool networkOffline = false;
		uint32_t dialogId = 0;
	};

	struct Decision
	{
		Action action = Action::PassThrough;
		RejectReason rejectReason = RejectReason::None;
		int retriesInWindow = 0;
	};

	bool IsRecoverableDialog(uint32_t dialogId);
	const char* RejectReasonName(RejectReason reason);

	class Tracker
	{
	public:
		Decision Evaluate(const Context& ctx, uint64_t nowMs);
		bool IsCoolingDown(uint64_t nowMs) const;
		void ClearCooldown();
		void Reset();

		int RetriesInWindow(uint64_t nowMs) const;
		uint64_t CooldownUntilMs() const { return m_cooldownUntilMs; }

	private:
		void Prune(uint64_t nowMs);

		uint64_t m_retryTimes[kMaxRetriesPerWindow] = {};
		int m_retryCount = 0;
		uint64_t m_cooldownUntilMs = 0;
	};
}
