#pragma once

#include "Core/ComRef.h"
#include "D3D9/Device11/Child.h"

#include <d3d11_4.h>

#include <vector>

namespace Device11
{
	class QueryHeap final : public Child<ID3D12QueryHeap>
	{
	public:
		explicit QueryHeap(ID3D12Device* device) : Child(device) {}

		HRESULT Create(ID3D11Device* device, UINT count)
		{
			const D3D11_QUERY_DESC desc = { D3D11_QUERY_TIMESTAMP, 0 };
			m_stamps.resize(count);
			for (ComRef<ID3D11Query>& stamp : m_stamps)
			{
				const HRESULT result = device->CreateQuery(&desc, stamp.Out());
				if (FAILED(result))
					return result;
			}

			return S_OK;
		}

		ID3D11Query* Stamp(UINT index) const { return index < m_stamps.size() ? m_stamps[index].Get() : nullptr; }

	private:
		std::vector<ComRef<ID3D11Query>> m_stamps;
	};
}
