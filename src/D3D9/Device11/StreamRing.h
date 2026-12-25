#pragma once

#include "D3D9/Device11/Context.h"

namespace Device11
{
	class StreamRing
	{
	public:
		StreamRing(Context& context, UINT bindFlags, UINT bytes, UINT alignment)
			: m_context(context), m_bindFlags(bindFlags), m_bytes(bytes), m_alignment(alignment)
		{
		}

		bool Prepare(UINT bytes);
		bool Write(const void* data, UINT dataBytes, UINT bytes, UINT& offset);
		ID3D11Buffer* Buffer() const { return m_buffer.Get(); }
		UINT Epoch() const { return m_epoch; }
		UINT Aligned(UINT bytes) const { return (bytes + m_alignment - 1) / m_alignment * m_alignment; }

	private:
		Context& m_context;
		UINT m_bindFlags;
		UINT m_bytes;
		UINT m_alignment;
		UINT m_used = 0;
		UINT m_epoch = 1;
		bool m_discard = true;
		ComRef<ID3D11Buffer> m_buffer;
	};
}
