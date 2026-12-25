#pragma once

namespace OnlineTrainingBattle
{
	bool Install();
	bool IsLive();

	void Initialize();
	void OnFrame();

	bool IsActive();
	bool HidesGauges();
	bool HasSaveState();

	void RequestReset();
	void RequestSaveState();
	void RequestLoadState();
	void RequestReturnToRoom();
	void ActivateForSpectator();
}
