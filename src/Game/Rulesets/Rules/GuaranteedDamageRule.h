#pragma once

namespace GuaranteedDamageRule
{
	constexpr int kPercent = 100;

	inline int Of(int damage, int percent, int correction)
	{
		if (percent < 1)
			return 0;

		return (correction != 0 ? percent * correction / kPercent : percent) * damage / kPercent;
	}
}
