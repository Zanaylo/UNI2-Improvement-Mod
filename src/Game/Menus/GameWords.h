#pragma once

#include <cstddef>

namespace GameWords
{
	using LookUpFn = const char*(*)(const char* text, const char** next);

	constexpr int kMaxDepth = 4;

	inline size_t ExpandInto(const char* text, LookUpFn lookUp, char* out, size_t used, size_t size, int depth)
	{
		while (*text != '\0' && used + 1 < size)
		{
			const char* next = nullptr;
			const char* const word = *text == '<' && depth < kMaxDepth ? lookUp(text, &next) : nullptr;

			if (word == nullptr || next == nullptr || next <= text)
			{
				out[used++] = *text++;
				continue;
			}

			used = ExpandInto(word, lookUp, out, used, size, depth + 1);
			text = next;
		}

		return used;
	}

	inline void Expand(const char* text, LookUpFn lookUp, char* out, size_t size)
	{
		if (out == nullptr || size == 0)
			return;

		out[text != nullptr ? ExpandInto(text, lookUp, out, 0, size, 0) : 0] = '\0';
	}

	void ToPlayerLanguage(const char* text, char* out, size_t size);
}
