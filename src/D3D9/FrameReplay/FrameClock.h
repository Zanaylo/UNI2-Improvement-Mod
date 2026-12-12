#pragma once

#include "Core/ComRef.h"
#include "D3D9/Batch2D/RecordClock.h"
#include "D3D9/FrameReplay/LabelCosts.h"
#include "D3D9/FrameReplay/RecordCost.h"

#include <d3d12.h>

#include <cstdint>

namespace FrameReplay
{
	class FrameClock : public Batch2D::IRecordClock
	{
	public:
		static constexpr uint32_t kMostStamps = 2048;
		static constexpr uint32_t kMostPairs = kMostStamps / 2;

		bool Create(ID3D12Device* device, ID3D12CommandQueue* queue);
		void Begin(ID3D12GraphicsCommandList* list) override;
		void Lap(Batch2D::RecordPhase phase) override;
		void End(ID3D12GraphicsCommandList* list) override;
		void Resolve(ID3D12GraphicsCommandList* list);
		void StampEveryDraw(bool every) { m_everyDraw = every; }
		TickCost Read(LabelCosts& labels);
		void Label(const char* label);

	private:
		double SinceMark();

		ComRef<ID3D12QueryHeap> m_queries;
		ComRef<ID3D12Resource> m_readback;
		uint64_t m_gpuFrequency = 0;
		int64_t m_cpuFrequency = 0;
		int64_t m_mark = 0;
		uint32_t m_stamps = 0;
		bool m_everyDraw = true;
		char m_next[LabelCost::kLabelSize] = {};
		char m_pairLabels[kMostPairs][LabelCost::kLabelSize] = {};
		TickCost m_cost = {};
	};
}
