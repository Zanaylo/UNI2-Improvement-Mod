#pragma once

#include "Core/ComRef.h"

#include <d3d11_4.h>

namespace Device11
{
	struct Context
	{
		ComRef<ID3D11Device5> device;
		ComRef<ID3D11DeviceContext4> immediate;
		ComRef<ID3D11Multithread> lock;
	};

	class ContextLock
	{
	public:
		explicit ContextLock(const Context& context) : m_lock(context.lock.Get()) { m_lock->Enter(); }
		~ContextLock() { m_lock->Leave(); }
		ContextLock(const ContextLock&) = delete;
		ContextLock& operator=(const ContextLock&) = delete;

	private:
		ID3D11Multithread* m_lock;
	};
}
