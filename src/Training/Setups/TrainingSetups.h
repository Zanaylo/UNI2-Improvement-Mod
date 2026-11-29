#pragma once

#include "Training/Setups/TrainingSetup.h"

namespace TrainingSetups
{
	const char* BlockedReason();

	void CurrentPair(int& outHomeChara, int& outDummyChara);

	bool Capture(TrainingSetup::Scope scope, TrainingSetup::Setup& out, const char*& outError);
	bool Apply(const TrainingSetup::Setup& setup, const char*& outError);
	void Tick();
}
