#include "Game/Characters/AddedCharacters.h"

#include "Core/FileIndex.h"
#include "Core/utils.h"
#include "Game/Characters/CharaSlots.h"

#include <Windows.h>

#include <algorithm>

namespace {

using AddedCharacters::Character;

constexpr const char* kCharacterFolder = "data";

// The art, the sounds and the palettes may differ between two players without a desync.
constexpr const char* kGameplayExtensions[] = { ".ha6", ".txt" };

SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<int> g_shipped;
std::vector<Character> g_added;
volatile long g_revision = 0;

bool IsGameplay(const std::string& key)
{
	return std::any_of(std::begin(kGameplayExtensions), std::end(kGameplayExtensions),
		[&key](const char* extension) { return EndsWithNoCase(key, extension); });
}

std::vector<AddedCharacters::File> FilesOf(const FileIndex& served, int number)
{
	const std::string folder = FileIndex::Join(kCharacterFolder, CharaSlots::FolderName(number)) + "\\";
	std::vector<AddedCharacters::File> files;

	for (const FileIndex::Map::value_type& entry : served.Entries())
	{
		if (entry.first.compare(0, folder.size(), folder) == 0 && IsGameplay(entry.first))
			files.push_back({ entry.first, entry.second });
	}

	return files;
}

void Store(std::vector<Character>& added)
{
	AcquireSRWLockExclusive(&g_lock);
	g_added.swap(added);
	++g_revision;
	ReleaseSRWLockExclusive(&g_lock);
}

}

void AddedCharacters::Learn(const FileIndex& served, const std::vector<int>& shipped, const std::vector<int>& defined)
{
	if (shipped.empty())
		return;

	std::vector<Character> added;

	for (const int number : defined)
	{
		if (std::find(shipped.begin(), shipped.end(), number) == shipped.end())
			added.push_back({ number, FilesOf(served, number) });
	}

	AcquireSRWLockExclusive(&g_lock);
	g_shipped = shipped;
	ReleaseSRWLockExclusive(&g_lock);

	Store(added);
}

void AddedCharacters::Clear()
{
	std::vector<Character> none;
	Store(none);
}

std::vector<int> AddedCharacters::Shipped()
{
	AcquireSRWLockShared(&g_lock);
	const std::vector<int> shipped = g_shipped;
	ReleaseSRWLockShared(&g_lock);
	return shipped;
}

std::vector<Character> AddedCharacters::List(long& outRevision)
{
	AcquireSRWLockShared(&g_lock);
	const std::vector<Character> added = g_added;
	outRevision = g_revision;
	ReleaseSRWLockShared(&g_lock);
	return added;
}

long AddedCharacters::Revision()
{
	return g_revision;
}
