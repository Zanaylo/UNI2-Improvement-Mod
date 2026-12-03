#pragma once

namespace SteamCallbackGate
{
	typedef bool(__stdcall* DropFn)(int callbackId, const void* data, void* user);

	void InstallEarly();
	void Verify();

	bool AddFilter(DropFn drop, void* user);
	void ClearFilters();
}
