#pragma once

#include "D3D9/Device11/Unsupported.h"

#include <d3d12.h>

#include <atomic>

namespace Device11
{
	template <typename Interface>
	class Object : public Interface
	{
	public:
		virtual ~Object() = default;

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
		{
			if (out == nullptr)
				return E_POINTER;

			*out = nullptr;
			if (id != __uuidof(IUnknown) && id != __uuidof(ID3D12Object) && id != __uuidof(Interface))
				return E_NOINTERFACE;

			AddRef();
			*out = static_cast<Interface*>(this);
			return S_OK;
		}

		ULONG STDMETHODCALLTYPE AddRef() override { return m_references.fetch_add(1, std::memory_order_relaxed) + 1; }

		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG left = m_references.fetch_sub(1, std::memory_order_acq_rel) - 1;
			if (left == 0)
				delete this;

			return left;
		}

		HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) override { return DXGI_ERROR_NOT_FOUND; }
		HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override { return S_OK; }

	private:
		std::atomic<ULONG> m_references{ 1 };
	};

	template <typename Interface>
	class Child : public Object<Interface>
	{
	public:
		explicit Child(ID3D12Device* device) : m_device(device) {}

		HRESULT STDMETHODCALLTYPE GetDevice(REFIID id, void** out) override { return m_device->QueryInterface(id, out); }

	private:
		ID3D12Device* m_device;
	};

	template <typename Made>
	HRESULT HandOver(Made* object, REFIID id, void** out)
	{
		const HRESULT result = object->QueryInterface(id, out);
		object->Release();
		return result;
	}
}
