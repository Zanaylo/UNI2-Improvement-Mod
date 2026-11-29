#include "Overlay/Rml/RmlSystem.h"

#include "Core/logger.h"

#include <Windows.h>

#include <algorithm>

RmlSystem::RmlSystem()
{
	LARGE_INTEGER value = {};
	QueryPerformanceFrequency(&value);
	m_frequency = static_cast<double>(value.QuadPart);
	QueryPerformanceCounter(&value);
	m_start = value.QuadPart;
}

double RmlSystem::GetElapsedTime()
{
	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);
	return static_cast<double>(now.QuadPart - m_start) / m_frequency;
}

void RmlSystem::JoinPath(Rml::String& translatedPath, const Rml::String& documentPath, const Rml::String& path)
{
	if (path.empty() || path.find("://") != Rml::String::npos || path[0] == '/' || path[0] == '\\' ||
		(path.size() >= 2 && path[1] == ':'))
	{
		translatedPath = path;
		return;
	}

	const size_t slash = documentPath.find_last_of("/\\");

	if (slash == Rml::String::npos)
	{
		translatedPath = path;
		return;
	}

	translatedPath = documentPath.substr(0, slash + 1) + path;
	std::replace(translatedPath.begin(), translatedPath.end(), '\\', '/');
}

bool RmlSystem::LogMessage(Rml::Log::Type type, const Rml::String& message)
{
	if (type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT || type == Rml::Log::LT_WARNING)
	{
		LOG_WARN("[RmlUi] %s", message.c_str());
		return true;
	}

	LOG("[RmlUi] %s", message.c_str());
	return true;
}
