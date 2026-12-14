#include "Game/Missions/MissionCatalog.h"

#include "Game/Missions/MissionRecipe.h"
#include "Game/Missions/MissionScript.h"

#include <algorithm>

namespace {

struct Word
{
	const char* name;
	const char* game;
};

// The game's words are Shift-JIS, compared byte for byte by GetSkillCheckTable.
constexpr Word kPositions[] = {
	{ "", "" },
	{ "center", "" },
	{ "corner", "\x92\x5B" },
	{ "corner_back", "\x92\x5B\x94\x77\x95\x89\x82\xA2" },
	{ "close", "\x8B\xDF\x8B\x97\x97\xA3" },
	{ "mid", "\x92\x86\x8B\x97\x97\xA3" },
	{ "far", "\x89\x93\x8B\x97\x97\xA3" },
};

constexpr Word kDummies[] = {
	{ "", "" },
	{ "stand", "\x97\xA7" },
	{ "crouch", "\x8B\xFC" },
	{ "jump", "\x83\x57\x83\x83\x83\x93\x83\x76" },
	{ "counter", "CH" },
	{ "stand_counter", "\x97\xA7" "CH" },
	{ "crouch_counter", "\x8B\xFC" "CH" },
	{ "guard", "\x83\x4B\x81\x5B\x83\x68" },
	{ "cpu", "COM" },
};

constexpr Word kGauges[] = {
	{ "", "" },
	{ "EX", "EX" },
	{ "IW", "IW" },
	{ "IWE", "IWE" },
	{ "CVO", "CVO" },
	{ "DCVO", "DCVO" },
	{ "CS", "CS" },
	{ "EXCS", "EXCS" },
};

template <size_t Count>
const char* Lookup(const Word (&words)[Count], const std::string& name)
{
	for (const Word& word : words)
	{
		if (name == word.name)
			return word.game;
	}

	return nullptr;
}

bool ValidId(const std::string& id)
{
	if (id.empty() || id.size() > MissionCatalog::kIdBytes)
		return false;

	return std::all_of(id.begin(), id.end(), [](char letter)
	{
		return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '_';
	});
}

bool Reject(std::string& outError, const std::string& why)
{
	outError = why;
	return false;
}

bool ValidText(const MissionSpec& spec, std::string& outError)
{
	if (spec.title.empty() || spec.title.size() > MissionCatalog::kTitleBytes)
		return Reject(outError, "the title must have 1 to " + std::to_string(MissionCatalog::kTitleBytes) + " bytes");

	if (spec.explanation.size() > MissionCatalog::kExplanationBytes)
	{
		return Reject(outError, "the explanation must have up to "
			+ std::to_string(MissionCatalog::kExplanationBytes) + " bytes");
	}

	if (spec.category.size() > MissionCatalog::kTitleBytes)
		return Reject(outError, "the category must have up to " + std::to_string(MissionCatalog::kTitleBytes) + " bytes");

	if (spec.categoryExplanation.size() > MissionCatalog::kExplanationBytes)
	{
		return Reject(outError, "the category_explanation must have up to "
			+ std::to_string(MissionCatalog::kExplanationBytes) + " bytes");
	}

	return true;
}

bool SameMission(const MissionSpec& left, const MissionSpec& right)
{
	return left.addon == right.addon && left.id == right.id;
}

bool HasCategory(const std::vector<MissionCatalog::Category>& categories, const std::string& name)
{
	for (const MissionCatalog::Category& category : categories)
	{
		if (category.name == name)
			return true;
	}

	return false;
}

bool ValidRecipe(const MissionSpec& spec, const SkillWords& words, std::string& outError)
{
	if (spec.recipe.empty() || spec.recipe.size() > MissionCatalog::kRecipeSteps)
	{
		return Reject(outError, "the recipe must have 1 to " + std::to_string(MissionCatalog::kRecipeSteps)
			+ " steps");
	}

	std::string unknown;

	if (MissionRecipe::UnknownWord(spec.recipe, words, unknown))
		return Reject(outError, "the game does not know the recipe step \"" + unknown + "\"");

	return true;
}

bool ValidOptions(const MissionSpec& spec, std::string& outError)
{
	if (MissionCatalog::PositionWord(spec.position) == nullptr)
		return Reject(outError, "unknown position \"" + spec.position + "\"");

	if (MissionCatalog::DummyWord(spec.dummy) == nullptr)
		return Reject(outError, "unknown dummy \"" + spec.dummy + "\"");

	if (MissionCatalog::GaugeWord(spec.gauge) == nullptr)
		return Reject(outError, "unknown gauge \"" + spec.gauge + "\"");

	for (const auto& item : spec.overrides)
	{
		if (!MissionScript::IsAllowedOverride(item.first))
			return Reject(outError, "unknown override \"" + item.first + "\"");
	}

	return true;
}

bool Valid(const MissionSpec& spec, const SkillWords& words, std::string& outError)
{
	if (!ValidId(spec.id))
	{
		return Reject(outError, "the id must have 1 to " + std::to_string(MissionCatalog::kIdBytes)
			+ " characters from a-z, 0-9 and _");
	}

	if (spec.character < 0 || spec.character >= MissionCatalog::kCharacterLimit)
		return Reject(outError, "unknown character " + std::to_string(spec.character));

	if (spec.demo.empty())
		return Reject(outError, "the mission needs its demo file");

	return ValidText(spec, outError) && ValidRecipe(spec, words, outError) && ValidOptions(spec, outError);
}

}

bool MissionCatalog::Add(const MissionSpec& spec, const SkillWords& words, std::string& outError)
{
	outError.clear();

	if (!Valid(spec, words, outError))
		return false;

	if (CategoriesWith(spec) > kCategoryLimit)
	{
		return Reject(outError, "this character already has " + std::to_string(kCategoryLimit)
			+ " add-on mission categories");
	}

	for (MissionSpec& existing : m_missions)
	{
		if (!SameMission(existing, spec))
			continue;

		existing = spec;
		return true;
	}

	if (static_cast<int>(Of(spec.character).size()) >= kPerCharacter)
		return Reject(outError, "this character's add-on mission list is full");

	m_missions.push_back(spec);
	return true;
}

bool MissionCatalog::Remove(const std::string& addon, const std::string& id)
{
	const auto found = std::find_if(m_missions.begin(), m_missions.end(), [&](const MissionSpec& mission)
	{
		return mission.addon == addon && mission.id == id;
	});

	if (found == m_missions.end())
		return false;

	m_missions.erase(found);
	return true;
}

int MissionCatalog::RemoveAddon(const std::string& addon)
{
	const size_t before = m_missions.size();

	m_missions.erase(std::remove_if(m_missions.begin(), m_missions.end(), [&](const MissionSpec& mission)
	{
		return mission.addon == addon;
	}), m_missions.end());

	return static_cast<int>(before - m_missions.size());
}

std::vector<const MissionSpec*> MissionCatalog::Of(int character) const
{
	std::vector<const MissionSpec*> out;

	for (const MissionSpec& mission : m_missions)
	{
		if (mission.character == character)
			out.push_back(&mission);
	}

	return out;
}

std::vector<MissionCatalog::Category> MissionCatalog::Categories(int character) const
{
	std::vector<Category> out;

	for (const MissionSpec* mission : Of(character))
	{
		auto found = out.begin();

		while (found != out.end() && found->name != mission->category)
			++found;

		if (found == out.end())
		{
			out.push_back({ mission->category, mission->categoryExplanation });
			continue;
		}

		if (found->explanation.empty())
			found->explanation = mission->categoryExplanation;
	}

	return out;
}

int MissionCatalog::CategoriesWith(const MissionSpec& spec) const
{
	std::vector<Category> categories = { { spec.category, std::string() } };

	for (const MissionSpec& mission : m_missions)
	{
		if (mission.character != spec.character || SameMission(mission, spec) || HasCategory(categories, mission.category))
			continue;

		categories.push_back({ mission.category, std::string() });
	}

	return static_cast<int>(categories.size());
}

std::vector<int> MissionCatalog::Characters() const
{
	std::vector<int> out;

	for (const MissionSpec& mission : m_missions)
	{
		if (std::find(out.begin(), out.end(), mission.character) == out.end())
			out.push_back(mission.character);
	}

	std::sort(out.begin(), out.end());
	return out;
}

const MissionSpec* MissionCatalog::Find(const std::string& addon, const std::string& id) const
{
	for (const MissionSpec& mission : m_missions)
	{
		if (mission.addon == addon && mission.id == id)
			return &mission;
	}

	return nullptr;
}

size_t MissionCatalog::Count() const
{
	return m_missions.size();
}

std::string MissionCatalog::StringId(int slot, const std::string& id)
{
	return "im" + std::to_string(slot) + "_" + id;
}

const char* MissionCatalog::PositionWord(const std::string& name)
{
	return Lookup(kPositions, name);
}

const char* MissionCatalog::DummyWord(const std::string& name)
{
	return Lookup(kDummies, name);
}

const char* MissionCatalog::GaugeWord(const std::string& name)
{
	return Lookup(kGauges, name);
}
