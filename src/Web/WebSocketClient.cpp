#include "Web/WebSocketClient.h"

#include "Core/info.h"
#include "Web/WebSocketUrl.h"

#include <Windows.h>
#include <winhttp.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#pragma comment(lib, "winhttp.lib")

namespace {

constexpr int kConnectTimeoutMs = 15000;
constexpr int kSendTimeoutMs = 15000;
constexpr int kReceiveTimeoutMs = 90000;
constexpr DWORD kKeepAliveMs = 15000;
constexpr DWORD kReadChunk = 4096;
constexpr size_t kMaxMessage = 1024u * 1024u;
constexpr size_t kMaxQueuedEvents = 512;
constexpr size_t kMaxQueuedEventBytes = 8u * 1024u * 1024u;
constexpr size_t kMaxOutboxMessages = 256;
constexpr size_t kMaxOutboxBytes = 4u * 1024u * 1024u;
constexpr USHORT kNormalClose = WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS;
constexpr int kHandshakeStatus = 101;

class Handle
{
public:
	explicit Handle(HINTERNET handle = nullptr) : m_handle(handle) {}
	~Handle()
	{
		if (m_handle != nullptr)
			WinHttpCloseHandle(m_handle);
	}

	Handle(const Handle&) = delete;
	Handle& operator=(const Handle&) = delete;

	HINTERNET Get() const { return m_handle; }
	explicit operator bool() const { return m_handle != nullptr; }

	void Reset(HINTERNET handle)
	{
		if (m_handle != nullptr)
			WinHttpCloseHandle(m_handle);

		m_handle = handle;
	}

private:
	HINTERNET m_handle;
};

struct Link
{
	Handle session;
	Handle connection;
	Handle socket;
};

std::wstring Widen(const std::string& text)
{
	if (text.empty())
		return std::wstring();

	const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);

	if (length <= 0)
		return std::wstring();

	std::wstring wide(static_cast<size_t>(length), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &wide[0], length);
	return wide;
}

std::string WindowsError(const char* step, DWORD code)
{
	char text[160] = {};
	_snprintf_s(text, _TRUNCATE, "%s failed (Windows error %lu)", step, code);
	return text;
}

HINTERNET OpenSession()
{
	const std::wstring agent = Widen(UNI2_IM_USER_AGENT);
	HINTERNET session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
		WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);

	if (session == nullptr)
		session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);

	if (session == nullptr)
		return nullptr;

	WinHttpSetTimeouts(session, 0, kConnectTimeoutMs, kSendTimeoutMs, kReceiveTimeoutMs);

	DWORD keepAlive = kKeepAliveMs;
	WinHttpSetOption(session, WINHTTP_OPTION_WEB_SOCKET_KEEPALIVE_INTERVAL, &keepAlive, sizeof(keepAlive));
	return session;
}

DWORD ReadStatus(HINTERNET request)
{
	DWORD status = 0;
	DWORD size = sizeof(status);

	WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
	return status;
}

bool Upgrade(const WebSocketUrl::Target& target, Link& link, std::string& outError)
{
	link.session.Reset(OpenSession());

	if (!link.session)
	{
		outError = WindowsError("opening the internet session", GetLastError());
		return false;
	}

	const std::wstring host = Widen(target.host);
	link.connection.Reset(WinHttpConnect(link.session.Get(), host.c_str(), target.port, 0));

	if (!link.connection)
	{
		outError = WindowsError("connecting", GetLastError());
		return false;
	}

	const std::wstring path = Widen(target.path);
	const Handle request(WinHttpOpenRequest(link.connection.Get(), L"GET", path.c_str(), nullptr,
		WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, target.secure ? WINHTTP_FLAG_SECURE : 0));

	if (!request)
	{
		outError = WindowsError("opening the request", GetLastError());
		return false;
	}

	if (!WinHttpSetOption(request.Get(), WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) ||
		!WinHttpSendRequest(request.Get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
		!WinHttpReceiveResponse(request.Get(), nullptr))
	{
		outError = WindowsError("the WebSocket handshake", GetLastError());
		return false;
	}

	const DWORD status = ReadStatus(request.Get());

	if (status != kHandshakeStatus)
	{
		outError = "the server answered HTTP " + std::to_string(status) + " instead of a WebSocket";
		return false;
	}

	link.socket.Reset(WinHttpWebSocketCompleteUpgrade(request.Get(), 0));

	if (!link.socket)
	{
		outError = WindowsError("completing the WebSocket upgrade", GetLastError());
		return false;
	}

	return true;
}

}

struct WebSocket::Connection::Shared
{
	std::mutex mutex;
	std::condition_variable wake;
	std::deque<std::string> outbox;
	size_t outboxBytes = 0;
	std::vector<Event> events;
	size_t eventBytes = 0;
	bool closeRequested = false;
	bool shutdownSent = false;
	bool finished = false;

	bool Push(EventKind kind, std::string text = std::string(), int code = 0)
	{
		std::lock_guard<std::mutex> lock(mutex);

		if (kind == EventKind::Message &&
			(events.size() >= kMaxQueuedEvents || kMaxQueuedEventBytes - eventBytes < text.size()))
		{
			return false;
		}

		eventBytes += text.size();
		events.push_back({ kind, std::move(text), code });
		return true;
	}

	bool IsCloseRequested()
	{
		std::lock_guard<std::mutex> lock(mutex);
		return closeRequested;
	}

	void RequestShutdown()
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			closeRequested = true;
		}
		wake.notify_all();
	}

	void Finish()
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			finished = true;
			outbox.clear();
			outboxBytes = 0;
		}
		wake.notify_all();
	}
};

namespace {

using Shared = WebSocket::Connection::Shared;
using WebSocket::EventKind;

void WriteLoop(Shared& shared, HINTERNET socket)
{
	for (;;)
	{
		std::string text;
		bool sendShutdown = false;

		{
			std::unique_lock<std::mutex> lock(shared.mutex);
			shared.wake.wait(lock, [&shared]
			{
				return shared.finished || !shared.outbox.empty() || (shared.closeRequested && !shared.shutdownSent);
			});

			if (shared.finished)
				return;

			if (!shared.outbox.empty())
			{
				text = std::move(shared.outbox.front());
				shared.outboxBytes -= text.size();
				shared.outbox.pop_front();
			}
			else
			{
				shared.shutdownSent = true;
				sendShutdown = true;
			}
		}

		if (sendShutdown)
		{
			WinHttpWebSocketShutdown(socket, kNormalClose, nullptr, 0);
			continue;
		}

		const DWORD sendErr = WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
			text.empty() ? nullptr : &text[0], static_cast<DWORD>(text.size()));

		if (sendErr != NO_ERROR)
		{
			shared.Finish();
			return;
		}
	}
}

std::string CloseReason(HINTERNET socket, USHORT& outCode)
{
	char reason[WINHTTP_WEB_SOCKET_MAX_CLOSE_REASON_LENGTH + 1] = {};
	DWORD length = 0;

	if (WinHttpWebSocketQueryCloseStatus(socket, &outCode, reason, WINHTTP_WEB_SOCKET_MAX_CLOSE_REASON_LENGTH,
		&length) != NO_ERROR)
	{
		outCode = 0;
		return std::string();
	}

	return std::string(reason, length);
}

void ReadLoop(Shared& shared, HINTERNET socket)
{
	std::string message;
	BYTE buffer[kReadChunk];

	for (;;)
	{
		if (shared.IsCloseRequested())
			return;

		DWORD read = 0;
		WINHTTP_WEB_SOCKET_BUFFER_TYPE type = WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
		const DWORD error = WinHttpWebSocketReceive(socket, buffer, kReadChunk, &read, &type);

		if (error != NO_ERROR)
		{
			shared.Push(EventKind::Closed, WindowsError("receiving", error));
			return;
		}

		if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE)
		{
			USHORT code = 0;
			std::string reason = CloseReason(socket, code);

			shared.RequestShutdown();
			shared.Push(EventKind::Closed, std::move(reason), code);
			return;
		}

		if (message.size() + read > kMaxMessage)
		{
			shared.Push(EventKind::Closed, "a message was larger than 1 MB");
			return;
		}

		message.append(reinterpret_cast<const char*>(buffer), read);

		if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE)
			continue;

		if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
		{
			if (!shared.Push(EventKind::Message, std::move(message)))
			{
				shared.Push(EventKind::Closed, "incoming message queue overflow");
				return;
			}
		}

		message.clear();
	}
}

void Run(std::shared_ptr<Shared> shared, WebSocketUrl::Target target)
{
	std::string error;
	Link link;

	if (!Upgrade(target, link, error))
	{
		shared->Push(EventKind::Closed, std::move(error));
		shared->Finish();
		return;
	}

	if (shared->IsCloseRequested())
	{
		shared->Finish();
		return;
	}

	shared->Push(EventKind::Open);

	std::thread writer(WriteLoop, std::ref(*shared), link.socket.Get());
	ReadLoop(*shared, link.socket.Get());
	shared->Finish();
	writer.join();
}

}

std::shared_ptr<WebSocket::Connection> WebSocket::Connection::Open(const std::string& url, std::string& outError)
{
	outError.clear();

	WebSocketUrl::Target target;

	if (!WebSocketUrl::Parse(url, target))
	{
		outError = "the address is not a ws:// or wss:// address";
		return nullptr;
	}

	std::shared_ptr<Shared> shared = std::make_shared<Shared>();
	std::thread(Run, shared, target).detach();
	return std::shared_ptr<Connection>(new Connection(std::move(shared)));
}

WebSocket::Connection::Connection(std::shared_ptr<Shared> shared) : m_shared(std::move(shared))
{
}

WebSocket::Connection::~Connection()
{
	Close();
}

void WebSocket::Connection::Send(std::string text)
{
	if (text.size() > kMaxMessage)
		return;

	{
		std::lock_guard<std::mutex> lock(m_shared->mutex);

		if (m_shared->finished || m_shared->closeRequested)
			return;

		if (m_shared->outbox.size() >= kMaxOutboxMessages || kMaxOutboxBytes - m_shared->outboxBytes < text.size())
			return;

		m_shared->outboxBytes += text.size();
		m_shared->outbox.push_back(std::move(text));
	}
	m_shared->wake.notify_all();
}

void WebSocket::Connection::Close()
{
	{
		std::lock_guard<std::mutex> lock(m_shared->mutex);
		m_shared->closeRequested = true;
	}
	m_shared->wake.notify_all();
}

void WebSocket::Connection::TakeEvents(std::vector<Event>& out)
{
	out.clear();

	std::lock_guard<std::mutex> lock(m_shared->mutex);
	out.swap(m_shared->events);
	m_shared->eventBytes = 0;
}
