#pragma once

#include "Core/ComRef.h"
#include "D3D9/FrameReplay/FrameCommands.h"
#include "D3D9/FrameReplay/MatrixSites.h"
#include "D3D9/Present12/ProgramMailbox.h"

#include <d3d12.h>

#include <atomic>
#include <cstdint>
#include <vector>

namespace FrameReplay
{
	struct KeptTarget
	{
		ID3D12Resource* target;
		ID3D12Resource* scratch;
	};

	class ProgramSlots : public IProgramRunner
	{
	public:
		static constexpr int kSlots = ProgramMailbox::kSlots;
		static constexpr int kNone = ProgramMailbox::kNone;

		bool Create(ID3D12Device* device, ID3D12CommandQueue* queue);
		void Release();

		int BeginWrite();
		void Publish(uint32_t serial, ID3D12Resource* picture);
		void Cancel();
		int Writing() const { return m_writing; }
		int TakeLatest(uint32_t& serial) { return m_mailbox.TakeLatest(serial); }
		void ReleaseHeld() { m_mailbox.ReleaseHeld(); }
		long Dropped() const { return m_mailbox.Dropped(); }

		ID3D12GraphicsCommandList* List(int slot) { return m_programs[slot].list.Get(); }
		std::vector<ComRef<ID3D12Resource>>& Keep(int slot) { return m_programs[slot].keep; }
		MatrixSites& Sites(int slot) { return m_programs[slot].sites; }
		ID3D12Resource* Picture(int slot) { return m_programs[slot].picture.Get(); }
		uint32_t Serial(int slot) const { return m_programs[slot].serial; }
		bool IsSlotUsed(int slot) const
		{
			return m_programs[slot].gameUse.load(std::memory_order_acquire) != 0 ||
				m_programs[slot].renderUse.load(std::memory_order_acquire) != 0;
		}

		ID3D12GraphicsCommandList* BeginSave(int slot);
		bool EndSave(int slot, std::vector<KeptTarget>&& kept);
		ID3D12GraphicsCommandList* Save(int slot) { return m_programs[slot].save.Get(); }
		const std::vector<KeptTarget>& Kept(int slot) const { return m_programs[slot].kept; }

		bool Close(int slot);
		void Run(int slot);
		void RunSaved(int slot);
		void NoteRenderUse(int slot, ID3D12Fence* fence, UINT64 value);
		void WaitForGame(int slot, HANDLE event);
		void WaitIdle();
		void RunFragment(ID3D12GraphicsCommandList* program) override;

	private:
		struct Program
		{
			ComRef<ID3D12CommandAllocator> allocator;
			ComRef<ID3D12GraphicsCommandList> list;
			ComRef<ID3D12CommandAllocator> saveAllocator;
			ComRef<ID3D12GraphicsCommandList> save;
			std::vector<KeptTarget> kept;
			std::vector<ComRef<ID3D12Resource>> keep;
			MatrixSites sites;
			ComRef<ID3D12Resource> picture;
			uint32_t serial = 0;
			std::atomic<UINT64> gameUse{ 0 };
			std::atomic<UINT64> renderUse{ 0 };
		};

		UINT64 Execute(ID3D12CommandList* const* lists, UINT count);
		static bool CreateList(ID3D12Device* device, ComRef<ID3D12CommandAllocator>& allocator, ComRef<ID3D12GraphicsCommandList>& list);
		void WaitFor(ID3D12Fence* fence, UINT64 value, HANDLE event);
		void WaitForSlot(int slot);

		ID3D12CommandQueue* m_queue = nullptr;
		ComRef<ID3D12Fence> m_fence;
		std::atomic<ID3D12Fence*> m_renderFence{ nullptr };
		HANDLE m_event = nullptr;
		UINT64 m_value = 0;
		Program m_programs[kSlots];
		ProgramMailbox m_mailbox;
		int m_writing = kNone;
	};
}
