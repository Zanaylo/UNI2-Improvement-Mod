#include "D3D9/FrameReplay/FrameClock.h"

#include "D3D9/Batch2D/D3D12Resources.h"

#include <windows.h>

#include <cstdio>

namespace FrameReplay {

namespace {

constexpr double kMillisecondsPerSecond = 1000.0;
constexpr uint32_t kStampsPerDraw = 2;
constexpr uint32_t kLastOfTheTick = 1;
constexpr const char* kUnlabelled = "unlabelled";

int64_t Now()
{
	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);
	return now.QuadPart;
}

}

bool FrameClock::Create(ID3D12Device* device, ID3D12CommandQueue* queue)
{
	LARGE_INTEGER frequency = {};
	QueryPerformanceFrequency(&frequency);
	m_cpuFrequency = frequency.QuadPart;

	const D3D12_QUERY_HEAP_DESC desc = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, kMostStamps, 0 };
	return SUCCEEDED(queue->GetTimestampFrequency(&m_gpuFrequency)) &&
		SUCCEEDED(device->CreateQueryHeap(&desc, __uuidof(ID3D12QueryHeap), m_queries.OutVoid())) &&
		SUCCEEDED(Batch2D::CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, kMostStamps * sizeof(uint64_t), D3D12_RESOURCE_STATE_COPY_DEST,
			m_readback));
}

double FrameClock::SinceMark()
{
	const int64_t now = Now();
	const double milliseconds = static_cast<double>(now - m_mark) * kMillisecondsPerSecond / static_cast<double>(m_cpuFrequency);
	m_mark = now;
	return milliseconds;
}

void FrameClock::Begin(ID3D12GraphicsCommandList* list)
{
	const bool stamping = m_everyDraw ? m_stamps + kStampsPerDraw <= kMostStamps : m_stamps == 0;
	if (stamping)
	{
		sprintf_s(m_pairLabels[m_stamps / kStampsPerDraw], "%s", m_next[0] != 0 ? m_next : kUnlabelled);
		list->EndQuery(m_queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, m_stamps++);
	}

	m_next[0] = 0;

	m_mark = Now();
}

void FrameClock::Lap(Batch2D::RecordPhase phase)
{
	m_cost.cpu[static_cast<int>(phase)] += SinceMark();
}

void FrameClock::End(ID3D12GraphicsCommandList* list)
{
	Lap(Batch2D::RecordPhase::Commands);
	++m_cost.draws;
	if (!m_everyDraw)
	{
		list->EndQuery(m_queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, kLastOfTheTick);
		m_stamps = kStampsPerDraw;
		return;
	}

	if (m_stamps % kStampsPerDraw != 0)
		list->EndQuery(m_queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, m_stamps++);
}

void FrameClock::Resolve(ID3D12GraphicsCommandList* list)
{
	if (m_stamps != 0)
		list->ResolveQueryData(m_queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, m_stamps, m_readback.Get(), 0);
}

void FrameClock::Label(const char* label)
{
	sprintf_s(m_next, "%s", label);
}

TickCost FrameClock::Read(LabelCosts& labels)
{
	TickCost cost = m_cost;
	const D3D12_RANGE range = { 0, m_stamps * sizeof(uint64_t) };
	const D3D12_RANGE nothingWritten = { 0, 0 };
	uint64_t* stamps = nullptr;
	if (m_stamps != 0 && SUCCEEDED(m_readback->Map(0, &range, reinterpret_cast<void**>(&stamps))))
	{
		cost.gpuDraws = PairedMilliseconds(stamps, m_stamps, m_gpuFrequency);
		cost.gpuSpan = SpanMilliseconds(stamps, m_stamps, m_gpuFrequency);
		for (uint32_t pair = 0; m_everyDraw && pair < m_stamps / kStampsPerDraw; ++pair)
			labels.Add(m_pairLabels[pair], PairedMilliseconds(stamps + pair * kStampsPerDraw, kStampsPerDraw, m_gpuFrequency));
		m_readback->Unmap(0, &nothingWritten);
	}

	m_cost = {};
	m_stamps = 0;
	return cost;
}

}
