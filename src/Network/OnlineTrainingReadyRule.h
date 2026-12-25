#pragma once

#include "Game/Engine/GameOffsets.h"

class OnlineTrainingReadyRule
{
public:
	bool ShouldClear(bool trainingRoom, bool roomOwner, int roomTask)
	{
		if (roomTask == GameOffsets::kRoomTaskBattle || roomTask == GameOffsets::kRoomTaskReloadScreen)
		{
			m_inMatch = true;
			return false;
		}

		const bool matchEnded = m_inMatch;
		m_inMatch = false;
		return matchEnded && trainingRoom && roomOwner;
	}

private:
	bool m_inMatch = false;
};
