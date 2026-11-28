#include "Training/Setups/SetupStore.h"

#include "Core/TextFile.h"
#include "Core/utils.h"

namespace {

constexpr char kFile[] = "Training\\Setups.txt";

}

std::vector<SetupList::Entry> SetupStore::Load()
{
	return SetupList::Parse(TextFile::ReadAll(GetModRootPath(kFile)));
}

bool SetupStore::Save(const std::vector<SetupList::Entry>& entries)
{
	return TextFile::WriteReplacing(GetModRootPath(kFile), SetupList::Serialize(entries));
}
