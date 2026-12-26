#include "Game/Engine/ResourceThread.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"

#include <Windows.h>

#include <cstdint>

bool ResourceThread::IsRunning()
{
	uint32_t loader = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRunningResourceThread)), loader))
		return true;

	if (loader == 0)
		return false;

	uint32_t handle = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(loader + GameOffsets::kResourceThreadHandle), handle))
		return true;

	if (handle == 0)
		return false;

	// The network menu never closes its loader, so the pointer stays set after the thread has ended.
	return WaitForSingleObject(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handle)), 0) == WAIT_TIMEOUT;
}
