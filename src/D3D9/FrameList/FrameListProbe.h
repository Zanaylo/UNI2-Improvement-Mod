#pragma once

#include "D3D9/FrameList/FramePairing.h"
#include "D3D9/FrameList/WorldTags.h"

#include <string>

namespace FrameListProbe
{
	struct Outline
	{
		float left;
		float top;
		float right;
		float bottom;
		FrameList::Kind kind;
	};

	bool Start();
	void Stop();
	void Measure();
	std::string Report();
	bool Dump(int ticks);

	int LastOutlines(const Outline*& outlines);
	bool IsRecording();
	const FrameList::WorldTags& Tags();

	void OnFrame();
}
