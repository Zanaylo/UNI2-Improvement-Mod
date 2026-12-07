#pragma once

#include <string>

struct IDirect3DDevice9;

namespace DeviceCensus
{
	bool Start(IDirect3DDevice9* device);
	void Stop();
	void OnFrame();
	std::string Report();
}
