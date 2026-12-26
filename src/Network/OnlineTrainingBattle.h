#pragma once

namespace OnlineTrainingBattle
{
	bool Install();
	bool IsLive();

	void Initialize();
	void OnFrame();

	bool IsActive();
	bool HidesGauges();
	int PeerSide();
	bool HasSaveState();

	void RequestReset();
	void RequestSaveState();
	void RequestLoadState();
	void RequestReturnToRoom();
	void ActivateForSpectator();
}
