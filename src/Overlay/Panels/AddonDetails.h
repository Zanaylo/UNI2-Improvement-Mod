#pragma once

#include "Addons/AddonManager.h"

#include <string>
#include <vector>

class AddonDetails
{
public:
	void Draw(const AddonManager::Record& record);
	void Release();

private:
	struct FieldState
	{
		bool boolValue = false;
		int intValue = 0;
		float floatValue = 0.0f;
		std::string textValue;
		char textBuffer[512] = {};
	};

	void Sync(const AddonManager::Record& record);
	void DrawHeader(const AddonManager::Record& record);
	void DrawSettings(const AddonManager::Record& record);

	std::string m_addonId;
	std::vector<FieldState> m_fields;
};
