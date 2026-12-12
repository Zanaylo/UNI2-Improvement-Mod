#include "D3D9/Present12/CommandRing.h"

#include <d3d12.h>

CommandRing::~CommandRing()
{
	Release();
}

bool CommandRing::Create(ID3D12Device* device)
{
	Release();

	if (device == nullptr)
		return false;

	for (ComRef<ID3D12CommandAllocator>& allocator : m_allocators)
	{
		if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
			allocator.OutVoid())))
		{
			Release();
			return false;
		}
	}

	const bool made =
		SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_allocators[0].Get(), nullptr,
			__uuidof(ID3D12GraphicsCommandList), m_list.OutVoid())) &&
		SUCCEEDED(m_list->Close()) &&
		SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), m_fence.OutVoid()));

	m_event = made ? CreateEventA(nullptr, FALSE, FALSE, nullptr) : nullptr;

	if (m_event == nullptr)
	{
		Release();
		return false;
	}

	return true;
}

ID3D12GraphicsCommandList* CommandRing::Begin()
{
	if (!m_list || m_recording)
		return nullptr;

	WaitFor(m_allocatorValues[m_next]);

	ID3D12CommandAllocator* const allocator = m_allocators[m_next].Get();

	if (FAILED(allocator->Reset()) || FAILED(m_list->Reset(allocator, nullptr)))
		return nullptr;

	m_recording = true;
	return m_list.Get();
}

UINT64 CommandRing::Submit(ID3D12CommandQueue* queue)
{
	return SubmitAfter(queue, nullptr, 0);
}

UINT64 CommandRing::SubmitAfter(ID3D12CommandQueue* queue, ID3D12CommandList* const* before, UINT beforeCount)
{
	if (!m_recording)
		return 0;

	m_recording = false;

	if (FAILED(m_list->Close()) || queue == nullptr || beforeCount > kMostBefore)
		return 0;

	ID3D12CommandList* lists[kMostBefore + 1] = {};
	for (UINT index = 0; index < beforeCount; ++index)
		lists[index] = before[index];

	lists[beforeCount] = m_list.Get();
	queue->ExecuteCommandLists(beforeCount + 1, lists);

	const UINT64 value = SignalNext(queue);

	if (value == 0)
	{
		m_next = (m_next + 1) % kDepth;
		return 0;
	}

	m_allocatorValues[m_next] = value;
	m_next = (m_next + 1) % kDepth;
	return value;
}

UINT64 CommandRing::Signal(ID3D12CommandQueue* queue)
{
	return queue != nullptr && m_fence ? SignalNext(queue) : 0;
}

UINT64 CommandRing::SignalNext(ID3D12CommandQueue* queue)
{
	const UINT64 value = m_lastValue + 1;

	if (FAILED(queue->Signal(m_fence.Get(), value)))
		return 0;

	m_lastValue = value;
	return value;
}

void CommandRing::WaitIdle()
{
	WaitFor(m_lastValue);
}

void CommandRing::Release()
{
	WaitIdle();

	for (ComRef<ID3D12CommandAllocator>& allocator : m_allocators)
		allocator.Reset();

	m_list.Reset();
	m_fence.Reset();

	if (m_event != nullptr)
		CloseHandle(m_event);

	m_event = nullptr;
	m_lastValue = 0;
	m_next = 0;
	m_recording = false;

	for (UINT64& value : m_allocatorValues)
		value = 0;
}

ID3D12Fence* CommandRing::Fence() const
{
	return m_fence.Get();
}

UINT64 CommandRing::Completed() const
{
	return m_fence ? m_fence->GetCompletedValue() : 0;
}

void CommandRing::WaitFor(UINT64 value)
{
	if (!m_fence || value == 0 || m_fence->GetCompletedValue() >= value)
		return;

	if (SUCCEEDED(m_fence->SetEventOnCompletion(value, m_event)))
		WaitForSingleObject(m_event, INFINITE);
}
