#include "D3D9/FrameReplay/FrameCommands.h"

namespace FrameReplay {

bool FrameCommands::Create(ID3D12Device* device, ID3D12CommandQueue* queue)
{
	m_queue = queue;
	return queue != nullptr && m_ring.Create(device);
}

ID3D12GraphicsCommandList* FrameCommands::List()
{
	if (m_list == nullptr)
		m_list = m_ring.Begin();

	return m_list;
}

UINT64 FrameCommands::Flush()
{
	if (m_list == nullptr)
		return m_last;

	if (m_list == m_program)
		return BreakProgram();

	m_list = nullptr;
	const UINT64 value = m_ring.Submit(m_queue);
	if (value == 0)
		return 0;

	m_last = value;
	return m_last;
}

void FrameCommands::WaitIdle()
{
	Flush();
	m_ring.WaitIdle();
}

void FrameCommands::Release()
{
	WaitIdle();
	m_ring.Release();
	m_queue = nullptr;
	m_last = 0;
}

void FrameCommands::BeginProgram(ID3D12GraphicsCommandList* program, IProgramRunner* runner)
{
	Flush();
	m_program = program;
	m_runner = runner;
	m_list = program;
}

bool FrameCommands::EndProgram()
{
	const bool intact = m_program != nullptr && m_list == m_program;
	if (intact)
		m_list = nullptr;

	m_program = nullptr;
	m_runner = nullptr;
	return intact;
}

UINT64 FrameCommands::BreakProgram()
{
	ID3D12GraphicsCommandList* program = m_program;
	m_list = nullptr;
	m_program = nullptr;
	m_runner->RunFragment(program);
	const UINT64 value = m_ring.Signal(m_queue);
	m_last = value != 0 ? value : m_last;
	return m_last;
}

}
