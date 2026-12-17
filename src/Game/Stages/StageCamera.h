#pragma once

namespace StageCamera
{
	constexpr float kMinSpeed = 0.1f;
	constexpr float kMaxSpeed = 20.0f;
	constexpr float kMinSensitivity = 0.1f;
	constexpr float kMaxSensitivity = 3.0f;

	void OnFrame();
	void AddWheel(int delta);

	bool IsActive();
	void SetActive(bool active);
	void RequestActive(bool active);
	bool CanActivate();
	void ResetCurrent();

	int ToggleKey();
	void SetToggleKey(int virtualKey);

	float Speed();
	void SetSpeed(float speed);
	void SaveSpeed();

	float Sensitivity();
	void SetSensitivity(float sensitivity);
	void SaveSensitivity();

	bool InvertY();
	void SetInvertY(bool invert);
}
