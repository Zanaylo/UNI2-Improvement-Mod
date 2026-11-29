#pragma once

#include <memory>
#include <string>
#include <vector>

namespace WebSocket
{
	enum class EventKind
	{
		Open,
		Message,
		Closed
	};

	struct Event
	{
		EventKind kind = EventKind::Open;
		std::string text;
		int code = 0;
	};

	class Connection
	{
	public:
		struct Shared;

		static std::shared_ptr<Connection> Open(const std::string& url, std::string& outError);

		~Connection();

		Connection(const Connection&) = delete;
		Connection& operator=(const Connection&) = delete;

		void Send(std::string text);
		void Close();
		void TakeEvents(std::vector<Event>& out);

	private:
		explicit Connection(std::shared_ptr<Shared> shared);

		std::shared_ptr<Shared> m_shared;
	};
}
