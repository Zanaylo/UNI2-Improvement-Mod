#pragma once

#include "Core/ComRef.h"
#include "D3D9/Device11/Child.h"

#include <d3d11_4.h>

namespace Device11
{
	class Fence final : public Child<ID3D12Fence>
	{
	public:
		explicit Fence(ID3D12Device* device) : Child(device) {}

		HRESULT Create(ID3D11Device5* device, UINT64 value)
		{
			return device->CreateFence(value, D3D11_FENCE_FLAG_NONE, __uuidof(ID3D11Fence), m_fence.OutVoid());
		}

		UINT64 STDMETHODCALLTYPE GetCompletedValue() override { return m_fence->GetCompletedValue(); }

		HRESULT STDMETHODCALLTYPE SetEventOnCompletion(UINT64 value, HANDLE event) override
		{
			return m_fence->SetEventOnCompletion(value, event);
		}

		HRESULT STDMETHODCALLTYPE Signal(UINT64) override { return Unsupported("ID3D12Fence::Signal"); }

		ID3D11Fence* Native() const { return m_fence.Get(); }

	private:
		ComRef<ID3D11Fence> m_fence;
	};
}
