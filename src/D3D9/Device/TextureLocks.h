#pragma once

#include <d3d9.h>

#include <cstdint>

namespace TextureLocks
{
	struct LockCall
	{
		IDirect3DTexture9* texture;
		DWORD flags;
		bool unlock;
		int64_t ticks;
	};

	class IObserver
	{
	public:
		virtual ~IObserver() = default;
		virtual void OnLockCall(const LockCall& call) = 0;
	};

	void AttachDevice(IDirect3DDevice9* device, void** deviceVtable);
	bool AddObserver(IObserver* observer);
	void RemoveObserver(IObserver* observer);
	void NotifyWrite(IDirect3DTexture9* texture, DWORD flags);
}
