#pragma once

#include <d3d12.h>

namespace Batch2D
{
	enum class RecordPhase
	{
		Pipeline,
		Upload,
		Commands,
	};

	constexpr int kRecordPhases = 3;

	class IRecordClock
	{
	public:
		virtual ~IRecordClock() = default;
		virtual void Begin(ID3D12GraphicsCommandList* list) = 0;
		virtual void Lap(RecordPhase phase) = 0;
		virtual void End(ID3D12GraphicsCommandList* list) = 0;
	};

	IRecordClock& NoClock();

	class ClockedRecord
	{
	public:
		ClockedRecord(IRecordClock& clock, ID3D12GraphicsCommandList* list) : m_clock(clock), m_list(list) { m_clock.Begin(m_list); }
		~ClockedRecord() { m_clock.End(m_list); }
		ClockedRecord(const ClockedRecord&) = delete;
		ClockedRecord& operator=(const ClockedRecord&) = delete;
		void Lap(RecordPhase phase) { m_clock.Lap(phase); }

	private:
		IRecordClock& m_clock;
		ID3D12GraphicsCommandList* m_list;
	};
}
