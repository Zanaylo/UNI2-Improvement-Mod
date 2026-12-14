#include "Network/RoomWatch/HistoryPlan.h"

#include <algorithm>
#include <climits>
#include <cstdint>

int HistoryPlan::LastToSend(int confirmed, int acked, int firstLive, int window)
{
	const int64_t cap = static_cast<int64_t>(acked) + static_cast<int64_t>(window);
	int64_t last = (std::min)(static_cast<int64_t>(confirmed), cap);

	if (firstLive != kUnknownFrame)
		last = (std::min)(last, static_cast<int64_t>(firstLive) - 1);

	if (last < INT_MIN)
		return INT_MIN;

	if (last > INT_MAX)
		return INT_MAX;

	return static_cast<int>(last);
}

bool HistoryPlan::IsDone(int acked, int firstLive)
{
	return firstLive != kUnknownFrame && static_cast<int64_t>(acked) >= static_cast<int64_t>(firstLive) - 1;
}
