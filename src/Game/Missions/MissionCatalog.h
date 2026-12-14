#pragma once

#include <string>
#include <utility>
#include <vector>

class SkillWords;

struct MissionSpec
{
	std::string addon;
	std::string id;
	int character = -1;
	std::string title;
	std::string explanation;
	std::vector<std::string> recipe;
	std::string position;
	std::string dummy;
	std::string gauge;
	std::string demo;
	std::string category;
	std::string categoryExplanation;
	// startpos, startdistance, grdtype, exstype, hptype of the game's mission table, set after
	// GetSkillCheckTable (grpdat/tutorial/_define.txt). uni2.missions.add only takes those keys.
	std::vector<std::pair<std::string, int>> overrides;
};

class MissionCatalog
{
public:
	static constexpr int kCharacterLimit = 39;
	static constexpr int kFirstSlot = 0x200;
	static constexpr int kSlotEnd = 0x3ef;
	static constexpr int kPerCharacter = kSlotEnd - kFirstSlot;
	static constexpr size_t kIdBytes = 20;
	static constexpr size_t kStringIdBytes = 32;
	static constexpr size_t kTitleBytes = 64;
	static constexpr size_t kExplanationBytes = 256;
	static constexpr size_t kRecipeSteps = 64;
	static constexpr int kCategoryLimit = 8;

	struct Category
	{
		std::string name;
		std::string explanation;
	};

	bool Add(const MissionSpec& spec, const SkillWords& words, std::string& outError);
	bool Remove(const std::string& addon, const std::string& id);
	int RemoveAddon(const std::string& addon);

	std::vector<const MissionSpec*> Of(int character) const;
	std::vector<int> Characters() const;
	std::vector<Category> Categories(int character) const;
	const MissionSpec* Find(const std::string& addon, const std::string& id) const;
	size_t Count() const;

	static std::string StringId(int slot, const std::string& id);

	static const char* PositionWord(const std::string& name);
	static const char* DummyWord(const std::string& name);
	static const char* GaugeWord(const std::string& name);

private:
	int CategoriesWith(const MissionSpec& spec) const;

	std::vector<MissionSpec> m_missions;
};
