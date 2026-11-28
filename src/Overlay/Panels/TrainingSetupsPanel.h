#pragma once

#include "Training/Setups/SetupList.h"
#include "Training/Setups/TrainingSetup.h"

#include <string>
#include <vector>

class TrainingSetupsPanel
{
public:
	void Draw();

private:
	void EnsureLoaded();
	void DrawScopeChoice(int homeChara, int dummyChara);
	void DrawButtons(const char* blocked);
	void DrawCodeField();
	void DrawSaveNamePopup();
	void DrawTable(int homeChara, int dummyChara);
	void DrawRow(int index, bool fits);
	void DrawRowMenu(int index);

	void Generate();
	void ApplyCode();
	void SaveCurrent(const std::string& name);
	void Delete(int index);
	void ShowCode(const std::string& code);
	void ReadCode();
	void Persist();
	void SetStatus(bool good, const char* english);

	std::vector<SetupList::Entry> m_entries;
	std::vector<char> m_code = std::vector<char>(64 * 1024);
	TrainingSetup::Setup m_decoded;
	bool m_codeValid = false;
	const char* m_codeProblem = nullptr;
	TrainingSetup::Scope m_scope = TrainingSetup::Scope::General;
	char m_saveName[64] = {};
	std::string m_status;
	bool m_statusGood = true;
	bool m_loaded = false;
	int m_selected = -1;
};
