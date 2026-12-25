#pragma once

namespace TrainingMenuPages
{
	constexpr int kGauges = 2;

	constexpr unsigned Bit(int page)
	{
		return 1u << page;
	}

	inline int Next(int from, int step, int total, unsigned hidden)
	{
		int page = from;

		for (int tried = 0; tried < total; ++tried)
		{
			page = ((page + step) % total + total) % total;

			if ((hidden & Bit(page)) == 0)
				return page;
		}

		return from;
	}

	inline int HiddenBefore(int page, unsigned hidden)
	{
		int count = 0;

		for (int i = 0; i < page; ++i)
			count += (hidden & Bit(i)) != 0 ? 1 : 0;

		return count;
	}
}
