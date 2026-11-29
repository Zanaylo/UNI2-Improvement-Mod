#pragma once

#include <atomic>
#include <string>
#include <thread>
#include <vector>

class AsyncFileDialog
{
public:
	~AsyncFileDialog();

	bool IsRunning() const;
	bool TakeResult(std::string& outPath);
	bool TakeResults(std::vector<std::string>& outPaths);

	void BeginOpen(const char* title, const char* filter);
	void BeginOpenMany(const char* title, const char* filter);
	void BeginFolder(const char* title);
	void BeginSave(const char* title, const char* filter, const char* defaultName);

private:
	void Join();

	std::thread m_worker;
	std::atomic<bool> m_running{ false };
	std::atomic<bool> m_ready{ false };
	bool m_picked = false;
	char m_path[512] = {};
	std::vector<std::string> m_paths;
};
