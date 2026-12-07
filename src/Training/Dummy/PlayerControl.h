#pragma once

#include "Training/Dummy/InputFrame.h"

#include <cstdint>

namespace PlayerControl
{
	using Input = InputFrame;

	enum Mode
	{
		Mode_Mine,
		Mode_Other,
		Mode_Both
	};

	constexpr int kMaxScript = 3600;

	bool Initialize();

	bool ReadInput(int player, Input& out);
	// Lever as the game fetched it this frame, in screen directions (ReadInput's follows the facing).
	uint8_t PadLever(int player);

	int GetDummySide();
	int GetHomeSide();

	void SetMode(Mode mode);
	Mode GetMode();

	void SetHeld(uint8_t lever, uint8_t buttons);
	void Tap(uint8_t lever, uint8_t buttons);

	void RunScript(int player, const Input* frames, int count);
	void StopScript(int player);
	bool IsScriptRunning(int player);
	int GetScriptFrame(int player);

	void Release();
	bool IsDriving();

	void Calibrate();
	bool IsCalibrating();

	void KeepAlive();

	void Update();

	void OnFrameUpdate();

	void OnPadFetched(void* out, int player);

	// Both sides read as neutral while a full-screen add-on UI is open (uni2.ui.set_modal).
	void SetPadBlocked(bool blocked);

	const char* GetStatus();
}
