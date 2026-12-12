#include "D3D9/Batch2D/EffectSources.h"

#include <map>

namespace {

struct Macro
{
	const char* name;
	const char* definition;
};

SRWLOCK g_lock = SRWLOCK_INIT;
std::map<const void*, EffectSources::Record> g_records;

}

void EffectSources::Note(const void* effect, const void* source, UINT bytes, const void* defines)
{
	if (effect == nullptr || source == nullptr || bytes == 0)
		return;

	Record record;
	record.source.assign(static_cast<const char*>(source), bytes);
	for (const Macro* macro = static_cast<const Macro*>(defines); macro != nullptr && macro->name != nullptr; ++macro)
		record.defines.emplace_back(macro->name, macro->definition != nullptr ? macro->definition : "");

	AcquireSRWLockExclusive(&g_lock);
	g_records[effect] = std::move(record);
	ReleaseSRWLockExclusive(&g_lock);
}

bool EffectSources::Of(const void* effect, Record& record)
{
	AcquireSRWLockShared(&g_lock);
	const auto found = g_records.find(effect);
	const bool known = found != g_records.end();
	if (known)
		record = found->second;

	ReleaseSRWLockShared(&g_lock);
	return known;
}

const void* EffectSources::First()
{
	AcquireSRWLockShared(&g_lock);
	const void* effect = g_records.empty() ? nullptr : g_records.begin()->first;
	ReleaseSRWLockShared(&g_lock);
	return effect;
}
