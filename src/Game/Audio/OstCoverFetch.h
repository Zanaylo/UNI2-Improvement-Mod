#pragma once

#include "Web/Job.h"

#include <set>
#include <string>
#include <vector>

class OstCoverFetch
{
public:
	void Start(const std::vector<std::string>& tagsWithoutCover);
	bool TakeFinished();
	void Retry(const std::string& tag);

private:
	Web::Job m_job;
	std::set<std::string> m_tried;
};
