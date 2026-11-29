#pragma once

#include <RmlUi/Core/SystemInterface.h>

class RmlSystem final : public Rml::SystemInterface
{
public:
	RmlSystem();

	double GetElapsedTime() override;
	void JoinPath(Rml::String& translatedPath, const Rml::String& documentPath, const Rml::String& path) override;
	bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;

private:
	long long m_start = 0;
	double m_frequency = 1.0;
};
