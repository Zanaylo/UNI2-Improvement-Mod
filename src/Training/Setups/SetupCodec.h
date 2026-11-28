#pragma once

#include "Training/Setups/TrainingSetup.h"

#include <string>

namespace SetupCodec
{
	enum class Result
	{
		Ok,
		NotACode,
		Damaged,
		NewerFormat,
	};

	std::string Encode(const TrainingSetup::Setup& setup);
	Result Decode(const std::string& code, TrainingSetup::Setup& out);
}
