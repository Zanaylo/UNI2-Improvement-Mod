#pragma once

class LoadStateCountdown
{
public:
	int OnStateLoaded(bool enabled, int frames, int slot);
	bool BeginReload(int selectedSlot);
	void Forget();

private:
	static constexpr int kNoSlot = -1;

	int m_loadedSlot = kNoSlot;
	bool m_reloading = false;
};
