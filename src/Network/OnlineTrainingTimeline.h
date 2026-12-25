#pragma once

#include "Network/OnlineTrainingProtocol.h"

#include <cstdint>

namespace OnlineTrainingTimeline
{
	constexpr int kFrames = 256;

	struct Moment
	{
		bool sidesInverted;
		uint32_t lifeRefresh;
		uint32_t frameCounter;
		OnlineTrainingProtocol::Command command;
		int8_t side;
		OnlineTrainingProtocol::TrainingConfig config;
		int32_t firstPlayerCommandFrame = OnlineTrainingProtocol::kNoFirstPlayerCommand;
		int32_t firstPlayerSettingsFrame = OnlineTrainingProtocol::kNoFirstPlayerCommand;
	};

	class Timeline
	{
	public:
		void Restart(const OnlineTrainingProtocol::TrainingConfig& config)
		{
			for (int32_t& frame : m_frames)
				frame = kUnused;

			m_startCaptured = false;
			m_start = { false, 0, 0, OnlineTrainingProtocol::Command::None, -1, config };
		}

		bool StartCaptured() const
		{
			return m_startCaptured;
		}

		void SetStartConfig(const OnlineTrainingProtocol::TrainingConfig& config)
		{
			m_start.config = config;
		}

		void CaptureStart(uint32_t lifeRefresh, uint32_t frameCounter)
		{
			if (m_startCaptured)
				return;

			m_startCaptured = true;
			m_start.lifeRefresh = lifeRefresh;
			m_start.frameCounter = frameCounter;
		}

		void Record(int32_t frame, const Moment& moment)
		{
			if (frame < 0)
				return;

			m_frames[frame % kFrames] = frame;
			m_moments[frame % kFrames] = moment;
		}

		const Moment* Before(int32_t frame) const
		{
			if (frame == 0)
				return &m_start;

			if (frame < 0 || m_frames[(frame - 1) % kFrames] != frame - 1)
				return nullptr;

			return &m_moments[(frame - 1) % kFrames];
		}

	private:
		static constexpr int32_t kUnused = -1;

		int32_t m_frames[kFrames] = {};
		Moment m_moments[kFrames] = {};
		Moment m_start = {};
		bool m_startCaptured = false;
	};

	class History
	{
	public:
		static constexpr int kCapacity = 128;

		struct Entry
		{
			int32_t frame;
			OnlineTrainingProtocol::TrainingConfig config;
		};

		void Clear()
		{
			m_count = 0;
			m_started = false;
		}

		void Begin(uint32_t epoch)
		{
			m_count = 0;
			m_epoch = epoch;
			m_started = true;
		}

		bool Add(uint32_t epoch, int32_t frame, const OnlineTrainingProtocol::TrainingConfig& config)
		{
			if (m_started && static_cast<int32_t>(epoch - m_epoch) < 0)
				return false;

			if (!m_started || epoch != m_epoch)
				Begin(epoch);

			for (int i = 0; i < m_count; ++i)
			{
				if (m_entries[i].frame != frame)
					continue;

				m_entries[i].config = config;
				return true;
			}

			if (m_count == kCapacity)
				DropOldestChange();

			m_entries[m_count++] = { frame, config };
			++m_added;
			return true;
		}

		bool Find(int32_t frame, OnlineTrainingProtocol::TrainingConfig& out) const
		{
			for (int i = m_count - 1; i >= 0; --i)
			{
				if (m_entries[i].frame != frame)
					continue;

				out = m_entries[i].config;
				return true;
			}

			return false;
		}

		int Count() const
		{
			return m_count;
		}

		unsigned Added() const
		{
			return m_added;
		}

		uint32_t Epoch() const
		{
			return m_epoch;
		}

		const Entry& At(int index) const
		{
			return m_entries[index];
		}

	private:
		void DropOldestChange()
		{
			const int first = m_entries[0].frame == 0 ? 1 : 0;

			for (int i = first; i + 1 < m_count; ++i)
				m_entries[i] = m_entries[i + 1];

			--m_count;
		}

		Entry m_entries[kCapacity] = {};
		int m_count = 0;
		unsigned m_added = 0;
		uint32_t m_epoch = 0;
		bool m_started = false;
	};
}
