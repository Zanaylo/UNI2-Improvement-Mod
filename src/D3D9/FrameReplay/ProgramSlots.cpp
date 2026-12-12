#include "D3D9/FrameReplay/ProgramSlots.h"

namespace FrameReplay {

bool ProgramSlots::Create(ID3D12Device* device, ID3D12CommandQueue* queue)
{
	Release();
	m_queue = queue;
	if (device == nullptr || queue == nullptr ||
		FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), m_fence.OutVoid())))
	{
		return false;
	}

	for (Program& program : m_programs)
	{
		if (!CreateList(device, program.allocator, program.list) || !CreateList(device, program.saveAllocator, program.save))
			return false;
	}

	m_event = CreateEventA(nullptr, FALSE, FALSE, nullptr);
	return m_event != nullptr;
}

void ProgramSlots::Release()
{
	WaitIdle();
	for (Program& program : m_programs)
	{
		program.list.Reset();
		program.allocator.Reset();
		program.save.Reset();
		program.saveAllocator.Reset();
		program.kept.clear();
		program.keep.clear();
		program.sites.Clear();
		program.picture.Reset();
		program.serial = 0;
		program.gameUse = 0;
		program.renderUse = 0;
	}

	if (m_event != nullptr)
		CloseHandle(m_event);

	m_event = nullptr;
	m_fence.Reset();
	m_renderFence = nullptr;
	m_value = 0;
	m_mailbox.Reset();
	m_writing = kNone;
}

int ProgramSlots::BeginWrite()
{
	m_writing = m_mailbox.BeginWrite();
	if (m_writing == kNone)
		return kNone;

	WaitForSlot(m_writing);
	Program& program = m_programs[m_writing];
	if (FAILED(program.allocator->Reset()) || FAILED(program.list->Reset(program.allocator.Get(), nullptr)))
	{
		Cancel();
		return kNone;
	}

	program.keep.clear();
	program.kept.clear();
	program.sites.Clear();
	program.picture.Reset();
	program.serial = 0;
	return m_writing;
}

ID3D12GraphicsCommandList* ProgramSlots::BeginSave(int slot)
{
	Program& program = m_programs[slot];
	if (FAILED(program.saveAllocator->Reset()) || FAILED(program.save->Reset(program.saveAllocator.Get(), nullptr)))
		return nullptr;

	return program.save.Get();
}

bool ProgramSlots::EndSave(int slot, std::vector<KeptTarget>&& kept)
{
	m_programs[slot].kept = std::move(kept);
	return SUCCEEDED(m_programs[slot].save->Close());
}

void ProgramSlots::Publish(uint32_t serial, ID3D12Resource* picture)
{
	if (m_writing == kNone)
		return;

	m_programs[m_writing].serial = serial;
	m_programs[m_writing].picture = ComRef<ID3D12Resource>::Share(picture);
	m_mailbox.EndWrite(serial);
	m_writing = kNone;
}

void ProgramSlots::Cancel()
{
	m_mailbox.CancelWrite();
	m_writing = kNone;
}

bool ProgramSlots::Close(int slot)
{
	return SUCCEEDED(m_programs[slot].list->Close());
}

void ProgramSlots::Run(int slot)
{
	ID3D12CommandList* const lists[] = { m_programs[slot].list.Get() };
	m_programs[slot].gameUse = Execute(lists, 1);
}

void ProgramSlots::RunSaved(int slot)
{
	ID3D12CommandList* const lists[] = { m_programs[slot].save.Get(), m_programs[slot].list.Get() };
	m_programs[slot].gameUse = Execute(lists, 2);
}

void ProgramSlots::RunFragment(ID3D12GraphicsCommandList* program)
{
	if (m_writing == kNone || program == nullptr || FAILED(program->Close()))
		return;

	ID3D12CommandList* const lists[] = { program };
	m_programs[m_writing].gameUse = Execute(lists, 1);
}

void ProgramSlots::NoteRenderUse(int slot, ID3D12Fence* fence, UINT64 value)
{
	m_renderFence.store(fence, std::memory_order_release);
	m_programs[slot].renderUse.store(value, std::memory_order_release);
}

void ProgramSlots::WaitForGame(int slot, HANDLE event)
{
	WaitFor(m_fence.Get(), m_programs[slot].gameUse.load(std::memory_order_acquire), event);
}

void ProgramSlots::WaitIdle()
{
	for (int slot = 0; slot < kSlots; ++slot)
		WaitForSlot(slot);
}

bool ProgramSlots::CreateList(ID3D12Device* device, ComRef<ID3D12CommandAllocator>& allocator, ComRef<ID3D12GraphicsCommandList>& list)
{
	return SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), allocator.OutVoid())) &&
		SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, __uuidof(ID3D12GraphicsCommandList),
			list.OutVoid())) &&
		SUCCEEDED(list->Close());
}

UINT64 ProgramSlots::Execute(ID3D12CommandList* const* lists, UINT count)
{
	m_queue->ExecuteCommandLists(count, lists);
	const UINT64 value = m_value + 1;
	if (FAILED(m_queue->Signal(m_fence.Get(), value)))
		return m_value;

	m_value = value;
	return value;
}

void ProgramSlots::WaitFor(ID3D12Fence* fence, UINT64 value, HANDLE event)
{
	if (fence == nullptr || value == 0 || fence->GetCompletedValue() >= value)
		return;

	if (SUCCEEDED(fence->SetEventOnCompletion(value, event)))
		WaitForSingleObject(event, INFINITE);
}

void ProgramSlots::WaitForSlot(int slot)
{
	if (m_event == nullptr)
		return;

	WaitFor(m_fence.Get(), m_programs[slot].gameUse.load(std::memory_order_acquire), m_event);
	const UINT64 renderUse = m_programs[slot].renderUse.load(std::memory_order_acquire);
	WaitFor(m_renderFence.load(std::memory_order_acquire), renderUse, m_event);
}

}
