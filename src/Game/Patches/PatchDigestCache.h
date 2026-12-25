#pragma once

#include <cstdint>

namespace PatchDigestCache
{
	bool Get(int patchIndex, uint32_t& out);
	void Forget();
}
