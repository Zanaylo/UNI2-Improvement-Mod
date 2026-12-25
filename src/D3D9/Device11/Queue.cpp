#include "D3D9/Device11/Queue.h"

#include "D3D9/Device11/Fence.h"

namespace Device11 {

void Queue::ExecuteCommandLists(UINT count, ID3D12CommandList* const* lists)
{
	const ContextLock lock(m_context);
	for (UINT index = 0; index < count; ++index)
		m_player.Play(*static_cast<const CommandList*>(static_cast<ID3D12GraphicsCommandList*>(lists[index])));

	m_player.Finish();
}

HRESULT Queue::Signal(ID3D12Fence* fence, UINT64 value)
{
	const ContextLock lock(m_context);
	const HRESULT result = m_context.immediate->Signal(static_cast<Fence*>(fence)->Native(), value);
	m_context.immediate->Flush();
	return result;
}

HRESULT Queue::GetTimestampFrequency(UINT64* frequency)
{
	const D3D11_QUERY_DESC desc = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
	ComRef<ID3D11Query> query;
	HRESULT result = m_context.device->CreateQuery(&desc, query.Out());
	if (FAILED(result))
		return result;

	const ContextLock lock(m_context);
	m_context.immediate->Begin(query.Get());
	m_context.immediate->End(query.Get());
	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data = {};
	do
		result = m_context.immediate->GetData(query.Get(), &data, sizeof(data), 0);
	while (result == S_FALSE);

	*frequency = data.Frequency;
	return result;
}

}
