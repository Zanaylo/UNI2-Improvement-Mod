#pragma once

namespace InputProbe
{

	void OnInterfaceCreated(void* directInput);

	int GetPadDeviceCount();
	void* GetPadDevice(int index);

	bool InstallApiProbes();

	void CountKeyboardState();
	void CountKeyState();
	void CountWindowMessage(unsigned int message);

	void MarkSamplerThread();

	void OnFrame();

	bool IsActive();
}
