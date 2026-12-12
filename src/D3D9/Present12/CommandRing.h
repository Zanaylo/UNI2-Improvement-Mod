#pragma once

#include "Core/ComRef.h"

#include <Windows.h>

struct ID3D12CommandAllocator;
struct ID3D12CommandList;
struct ID3D12CommandQueue;
struct ID3D12Device;
struct ID3D12Fence;
struct ID3D12GraphicsCommandList;

class CommandRing
{
public:
	static constexpr int kDepth = 3;
	static constexpr UINT kMostBefore = 3;

	CommandRing() = default;
	CommandRing(const CommandRing&) = delete;
	CommandRing& operator=(const CommandRing&) = delete;
	~CommandRing();

	bool Create(ID3D12Device* device);
	ID3D12GraphicsCommandList* Begin();
	UINT64 Submit(ID3D12CommandQueue* queue);
	UINT64 SubmitAfter(ID3D12CommandQueue* queue, ID3D12CommandList* const* before, UINT beforeCount);
	UINT64 Signal(ID3D12CommandQueue* queue);
	void WaitIdle();
	void Release();

	ID3D12Fence* Fence() const;
	UINT64 Completed() const;
	int CurrentSlot() const { return m_next; }

private:
	void WaitFor(UINT64 value);
	UINT64 SignalNext(ID3D12CommandQueue* queue);

	ComRef<ID3D12CommandAllocator> m_allocators[kDepth];
	UINT64 m_allocatorValues[kDepth] = {};
	ComRef<ID3D12GraphicsCommandList> m_list;
	ComRef<ID3D12Fence> m_fence;
	HANDLE m_event = nullptr;
	UINT64 m_lastValue = 0;
	int m_next = 0;
	bool m_recording = false;
};
