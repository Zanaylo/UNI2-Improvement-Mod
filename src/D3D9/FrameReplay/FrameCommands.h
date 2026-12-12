#pragma once

#include "D3D9/Present12/CommandRing.h"

#include <d3d12.h>

namespace FrameReplay
{
	class IProgramRunner
	{
	public:
		virtual ~IProgramRunner() = default;
		virtual void RunFragment(ID3D12GraphicsCommandList* program) = 0;
	};

	class FrameCommands
	{
	public:
		bool Create(ID3D12Device* device, ID3D12CommandQueue* queue);
		ID3D12GraphicsCommandList* List();
		UINT64 Flush();
		void WaitIdle();
		ID3D12Fence* Fence() const { return m_ring.Fence(); }
		void Release();

		void BeginProgram(ID3D12GraphicsCommandList* program, IProgramRunner* runner);
		bool EndProgram();

	private:
		UINT64 BreakProgram();

		CommandRing m_ring;
		ID3D12CommandQueue* m_queue = nullptr;
		ID3D12GraphicsCommandList* m_list = nullptr;
		ID3D12GraphicsCommandList* m_program = nullptr;
		IProgramRunner* m_runner = nullptr;
		UINT64 m_last = 0;
	};
}
