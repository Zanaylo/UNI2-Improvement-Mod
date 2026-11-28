#include "Core/TextFile.h"

#include <Windows.h>

#include <cstdio>

namespace {

constexpr char kTemporarySuffix[] = ".tmp";
constexpr char kSeparator = '\\';

void MakeParentFolders(const std::string& path)
{
	for (size_t at = path.find(kSeparator); at != std::string::npos; at = path.find(kSeparator, at + 1))
		CreateDirectoryA(path.substr(0, at).c_str(), nullptr);
}

}

std::string TextFile::ReadAll(const std::string& path)
{
	FILE* file = nullptr;

	if (fopen_s(&file, path.c_str(), "rb") != 0 || file == nullptr)
		return std::string();

	std::string text;
	char chunk[4096] = {};

	for (size_t read = fread(chunk, 1, sizeof(chunk), file); read > 0; read = fread(chunk, 1, sizeof(chunk), file))
		text.append(chunk, read);

	fclose(file);
	return text;
}

bool TextFile::WriteReplacing(const std::string& path, const std::string& text)
{
	MakeParentFolders(path);

	const std::string temporary = path + kTemporarySuffix;
	FILE* file = nullptr;

	if (fopen_s(&file, temporary.c_str(), "wb") != 0 || file == nullptr)
		return false;

	const bool written = fwrite(text.data(), 1, text.size(), file) == text.size();
	fclose(file);

	if (written && MoveFileExA(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
		return true;

	DeleteFileA(temporary.c_str());
	return false;
}
