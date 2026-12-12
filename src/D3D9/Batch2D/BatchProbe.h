#pragma once

#include <string>

namespace BatchProbe
{
	bool Start();
	void Stop();
	bool Dump();
	std::string Report();

	void OnFrame();
}
