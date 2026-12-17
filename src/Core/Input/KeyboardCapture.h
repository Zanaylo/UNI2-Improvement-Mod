#pragma once

namespace KeyboardCapture
{
	void SetTextInputActive(bool active);

	void SetKeyCaptureActive(bool active);
	void DecayKeyCapture();

	void ReleaseAll();

	void SetModalScreen(bool active);
	void SetLuaModalScreen(bool active);
	void SetCameraMode(bool active);

	bool IsKeyCaptureActive();
	bool HoldsKeyboard();
}
