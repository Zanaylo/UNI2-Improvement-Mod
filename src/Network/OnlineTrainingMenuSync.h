#pragma once

#include "Network/OnlineTrainingProtocol.h"

#include <cstdint>

class OnlineTrainingMenuSync
{
public:
	using Config = OnlineTrainingProtocol::TrainingConfig;

	static constexpr uint32_t kSettleMs = 200;
	static constexpr uint32_t kResendMs = 1000;
	static constexpr uint32_t kDrainMs = 3000;

	struct Step
	{
		bool send;
		Config config;
		bool refresh;
		Config menu;
	};

	void Open(const Config& active)
	{
		*this = {};
		m_base = active;
		m_menu = active;
	}

	void Close(uint32_t now)
	{
		m_closing = true;
		m_closedMs = now;
	}

	bool IsPending(uint32_t now) const
	{
		return m_closing && m_edited && now - m_closedMs < kDrainMs;
	}

	const Config& Menu() const
	{
		return m_menu;
	}

	Step Update(int side, const Config& menu, const Config& active, uint32_t now, bool sending)
	{
		if (!OnlineTrainingProtocol::TrainingConfigEqual(menu, m_menu))
			m_editedMs = now;

		m_menu = OnlineTrainingProtocol::FollowActive(side, menu, m_base, active);
		m_base = active;

		const Config wanted = OnlineTrainingProtocol::MergeMenuEdits(side, active, m_menu, active);
		m_edited = !OnlineTrainingProtocol::TrainingConfigEqual(wanted, active);

		const Config ready = ReadyToSend(wanted, active);
		const Step step = { MaySend(ready, active, now, sending), ready,
			!OnlineTrainingProtocol::TrainingConfigEqual(m_menu, menu), m_menu };

		if (!m_edited)
			m_sent = false;

		if (step.send)
		{
			m_sent = true;
			m_sentConfig = ready;
			m_sentMs = now;
		}

		return step;
	}

private:
	Config ReadyToSend(const Config& wanted, const Config& active) const
	{
		if (m_closing || !OnlineTrainingProtocol::RestartsRound(active, wanted))
			return wanted;

		Config ready = wanted;
		ready.charaGauge = active.charaGauge;
		return ready;
	}

	bool MaySend(const Config& ready, const Config& active, uint32_t now, bool sending) const
	{
		if (OnlineTrainingProtocol::TrainingConfigEqual(ready, active) || sending || (!m_closing && now - m_editedMs < kSettleMs))
			return false;

		return !m_sent || !OnlineTrainingProtocol::TrainingConfigEqual(ready, m_sentConfig) ||
			now - m_sentMs >= kResendMs;
	}

	Config m_base = OnlineTrainingProtocol::CanonicalDefaults();
	Config m_menu = OnlineTrainingProtocol::CanonicalDefaults();
	Config m_sentConfig = {};
	uint32_t m_editedMs = 0;
	uint32_t m_sentMs = 0;
	uint32_t m_closedMs = 0;
	bool m_edited = false;
	bool m_sent = false;
	bool m_closing = false;
};
