#pragma once

#include "Core/BackgroundJob.h"
#include "Core/Config/interfaces.h"
#include "Network/PaletteHub/PaletteHubClient.h"
#include "Network/PaletteHub/PaletteHubSession.h"
#include "Network/PaletteHub/PaletteHubTicket.h"

#include <atomic>
#include <functional>
#include <string>
#include <utility>
#include <vector>

struct PaletteHubProgress
{
	std::atomic<int> done{ 0 };
	std::atomic<int> total{ 0 };
	std::atomic<bool> cancel{ false };
};

enum class PaletteHubSignIn
{
	None,
	Required,
	Optional,
};

template <typename Outcome>
class PaletteHubJob
{
public:
	using Work = std::function<void(const PaletteHubClient& client, const std::string& token, Outcome& outcome,
		PaletteHubProgress& progress)>;

	enum class Start
	{
		Started,
		Busy,
		NoSteam,
	};

	explicit PaletteHubJob(const char* name)
		: m_job(name)
	{
	}

	bool IsBusy() const { return m_job.IsBusy(); }
	const PaletteHubProgress& Progress() const { return m_progress; }
	void RequestCancel() { m_progress.cancel = true; }

	Start Run(PaletteHubSignIn signIn, Work work)
	{
		if (m_job.IsBusy())
			return Start::Busy;

		std::vector<uint8_t> ticket;

		if (signIn != PaletteHubSignIn::None && !m_ticket.Take(ticket) && signIn == PaletteHubSignIn::Required)
			return Start::NoSteam;

		m_wanted = true;
		m_progress.done = 0;
		m_progress.total = 0;
		m_progress.cancel = false;

		PaletteHubClient client(g_settings.paletteHubUrl);

		const bool started = m_job.Start([this, signIn, client = std::move(client), ticket = std::move(ticket),
			work = std::move(work)]()
		{
			Outcome outcome;
			std::string token;

			const bool signedIn = signIn == PaletteHubSignIn::None ||
				PaletteHubSession::Ensure(client, ticket, token, outcome.error);

			if (signedIn || signIn == PaletteHubSignIn::Optional)
				work(client, token, outcome, m_progress);

			if (!m_wanted)
				return false;

			m_outcome = std::move(outcome);
			return true;
		});

		return started ? Start::Started : Start::Busy;
	}

	bool Take(Outcome& out)
	{
		m_ticket.CancelWhenIdle(m_job.IsBusy());

		if (!m_job.ConsumeFinished())
			return false;

		out = std::move(m_outcome);
		m_outcome = Outcome();
		return true;
	}

	void Abandon()
	{
		m_wanted = false;
		m_progress.cancel = true;
		m_ticket.CancelWhenIdle(m_job.IsBusy());
	}

private:
	BackgroundJob m_job;
	Outcome m_outcome;
	PaletteHubProgress m_progress;
	PaletteHubTicket m_ticket;
	std::atomic<bool> m_wanted{ false };
};
