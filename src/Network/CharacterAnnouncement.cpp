#include "Network/CharacterAnnouncement.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using CharacterAnnouncement::Entry;
using CharacterAnnouncement::File;

constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;
constexpr size_t kFingerprintDigits = 16;
constexpr size_t kMostNumberDigits = 4;
constexpr char kNumberEnd = ':';
constexpr char kEntryEnd = ',';
constexpr const char* kDecimal = "0123456789";
constexpr const char* kHex = "0123456789abcdef";

uint64_t Mix(uint64_t hash, const std::string& bytes)
{
	for (const char c : bytes)
		hash = (hash ^ static_cast<unsigned char>(c)) * kFnvPrime;

	return hash;
}

uint64_t MixSized(uint64_t hash, const std::string& bytes)
{
	return Mix(Mix(hash, std::to_string(bytes.size()) + kNumberEnd), bytes);
}

bool DecodeOne(const char*& at, Entry& out)
{
	const size_t digits = strspn(at, kDecimal);

	if (digits == 0 || digits > kMostNumberDigits || at[digits] != kNumberEnd)
		return false;

	const char* const fingerprint = at + digits + 1;

	if (strspn(fingerprint, kHex) != kFingerprintDigits)
		return false;

	out.number = atoi(at);
	out.fingerprint = strtoull(fingerprint, nullptr, 16);
	at = fingerprint + kFingerprintDigits;
	return true;
}

bool Holds(const std::vector<Entry>& entries, const Entry& wanted)
{
	return std::any_of(entries.begin(), entries.end(), [&wanted](const Entry& entry)
		{ return entry.number == wanted.number && entry.fingerprint == wanted.fingerprint; });
}

}

uint64_t CharacterAnnouncement::Fingerprint(std::vector<File> files)
{
	std::sort(files.begin(), files.end(), [](const File& left, const File& right) { return left.name < right.name; });

	uint64_t hash = kFnvOffset;

	for (const File& file : files)
		hash = MixSized(MixSized(hash, file.name), file.content);

	return hash;
}

std::string CharacterAnnouncement::Encode(const std::vector<Entry>& entries)
{
	std::string text;

	for (const Entry& entry : entries)
	{
		char one[32] = {};
		sprintf_s(one, "%d%c%016llx", entry.number, kNumberEnd, static_cast<unsigned long long>(entry.fingerprint));

		if (!text.empty())
			text += kEntryEnd;

		text += one;
	}

	return text;
}

std::vector<Entry> CharacterAnnouncement::Decode(const char* text)
{
	if (text == nullptr || text[0] == '\0')
		return {};

	std::vector<Entry> entries;

	for (const char* at = text;; ++at)
	{
		Entry entry = {};

		if (!DecodeOne(at, entry))
			return {};

		entries.push_back(entry);

		if (*at == '\0')
			return entries;

		if (*at != kEntryEnd)
			return {};
	}
}

std::vector<int> CharacterAnnouncement::Shared(const std::vector<Entry>& own,
	const std::vector<std::vector<Entry>>& others)
{
	std::vector<int> shared;

	for (const Entry& entry : own)
	{
		const bool everywhere = std::all_of(others.begin(), others.end(),
			[&entry](const std::vector<Entry>& other) { return Holds(other, entry); });

		if (everywhere)
			shared.push_back(entry.number);
	}

	return shared;
}
