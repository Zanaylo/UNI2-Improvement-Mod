#include "D3D9/Batch2D/RecordClock.h"

namespace Batch2D {

namespace {

class Unclocked : public IRecordClock
{
public:
	void Begin(ID3D12GraphicsCommandList*) override {}
	void Lap(RecordPhase) override {}
	void End(ID3D12GraphicsCommandList*) override {}
};

Unclocked g_unclocked;

}

IRecordClock& NoClock()
{
	return g_unclocked;
}

}
