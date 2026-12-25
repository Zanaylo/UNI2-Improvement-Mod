#pragma once

#include <cstdarg>

namespace NetLog
{
	void Shutdown();

	bool IsEnabled();

	void Write(const char* format, ...);
	void WriteV(const char* prefix, const char* format, va_list args);

	bool IsOverBudget();

	unsigned Dropped();
	const char* Path();
}
