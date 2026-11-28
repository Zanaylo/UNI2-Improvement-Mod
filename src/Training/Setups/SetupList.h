#pragma once

#include "Training/Setups/TrainingSetup.h"

#include <string>
#include <vector>

namespace SetupList
{
	struct Entry
	{
		std::string name;
		TrainingSetup::Scope scope = TrainingSetup::Scope::General;
		int homeChara = -1;
		int dummyChara = -1;
		std::string created;
		std::string code;
	};

	std::string Serialize(const std::vector<Entry>& entries);
	std::vector<Entry> Parse(const std::string& text);
	std::string CleanName(const std::string& name);
	bool FitsPair(const Entry& entry, int homeChara, int dummyChara);
}
