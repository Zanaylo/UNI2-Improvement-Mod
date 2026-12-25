#include "D3D9/Device11/Unsupported.h"

#include <atomic>

namespace Device11 {

namespace {

std::atomic<const char*> g_call{ nullptr };

}

void NoteUnsupported(const char* call)
{
	g_call.store(call, std::memory_order_release);
}

HRESULT Unsupported(const char* call)
{
	NoteUnsupported(call);
	return E_NOTIMPL;
}

const char* TakeUnsupported()
{
	return g_call.exchange(nullptr, std::memory_order_acq_rel);
}

}
