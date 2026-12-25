#include "D3D9/Device11/StreamRing.h"

#include <cstdint>
#include <cstring>

namespace Device11 {

bool StreamRing::Prepare(UINT bytes)
{
	if (m_buffer && bytes <= m_bytes - m_used)
		return true;

	m_used = 0;
	m_discard = true;
	++m_epoch;
	if (m_buffer && bytes <= m_bytes)
		return true;

	while (m_bytes < bytes)
		m_bytes *= 2;

	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = m_bytes;
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.BindFlags = m_bindFlags;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	return SUCCEEDED(m_context.device->CreateBuffer(&desc, nullptr, m_buffer.Out()));
}

bool StreamRing::Write(const void* data, UINT dataBytes, UINT bytes, UINT& offset)
{
	if (!m_buffer || bytes > m_bytes - m_used)
		return false;

	D3D11_MAPPED_SUBRESOURCE mapped = {};
	const D3D11_MAP how = m_discard ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE;
	if (FAILED(m_context.immediate->Map(m_buffer.Get(), 0, how, 0, &mapped)))
		return false;

	uint8_t* const to = static_cast<uint8_t*>(mapped.pData) + m_used;
	memcpy(to, data, dataBytes);
	memset(to + dataBytes, 0, bytes - dataBytes);
	m_context.immediate->Unmap(m_buffer.Get(), 0);
	offset = m_used;
	m_used += Aligned(bytes);
	m_used = m_used < m_bytes ? m_used : m_bytes;
	m_discard = false;
	return true;
}

}
