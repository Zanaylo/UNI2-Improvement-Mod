#pragma once

#include "Core/AsyncFileDialog.h"

#include <string>

class SoundEffectsImport
{
public:
	void Draw();

private:
	void TakeFolder(const std::string& picked);

	AsyncFileDialog m_folder;
	bool m_started = false;
	char m_status[192] = {};
};
