#include "D3D9/Batch2D/TargetViews.h"

namespace Batch2D {

bool SameTargetViews(const TargetViews& left, const TargetViews& right)
{
	if (left.targetCount != right.targetCount || left.depth != right.depth || left.depthFormat != right.depthFormat)
		return false;

	for (UINT target = 0; target < left.targetCount && target < kMostViewTargets; ++target)
	{
		if (left.targets[target] != right.targets[target])
			return false;
	}

	return true;
}

}
