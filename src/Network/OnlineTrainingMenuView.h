#pragma once

#include "Network/ModChannel.h"
#include "Network/OnlineTrainingProtocol.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace OnlineTrainingMenuView
{
	constexpr int kMaxRows = 12;
	constexpr int kTitleBytes = 64;
	constexpr int kWordBytes = 64;
	constexpr int kValueBytes = 48;
	constexpr int kMaxPacketBytes = 1536;
	constexpr int kNoRow = -1;

	struct Row
	{
		int id;
		char word[kWordBytes];
		char value[kValueBytes];
	};

	struct View
	{
		bool open;
		int cursor;
		int rowCount;
		char title[kTitleBytes];
		Row rows[kMaxRows];
	};

#pragma pack(push, 1)
	struct Prefix
	{
		ModChannel::Header header;
		uint8_t msgType;
		uint64_t lobbyId;
		uint8_t open;
		int8_t cursor;
		uint8_t rowCount;
	};
#pragma pack(pop)

	static_assert(kTitleBytes + kMaxRows * (sizeof(uint16_t) + kWordBytes + kValueBytes) + sizeof(Prefix) <=
		kMaxPacketBytes, "a full menu page has to fit in one packet");

	inline bool Same(const View& a, const View& b)
	{
		if (a.open != b.open || a.cursor != b.cursor || a.rowCount != b.rowCount || strcmp(a.title, b.title) != 0)
			return false;

		for (int i = 0; i < a.rowCount; ++i)
		{
			if (a.rows[i].id != b.rows[i].id || strcmp(a.rows[i].word, b.rows[i].word) != 0 ||
				strcmp(a.rows[i].value, b.rows[i].value) != 0)
				return false;
		}

		return true;
	}

	inline int Append(uint8_t* packet, int used, const void* data, size_t size)
	{
		memcpy(packet + used, data, size);
		return used + static_cast<int>(size);
	}

	inline int Encode(const View& view, uint64_t lobbyId, uint8_t* packet, size_t size)
	{
		if (size < kMaxPacketBytes || view.rowCount < 0 || view.rowCount > kMaxRows)
			return 0;

		const Prefix prefix = {
			{ ModChannel::kMagic, OnlineTrainingProtocol::kPacketVersion, ModChannel::kKindOnlineTraining },
			OnlineTrainingProtocol::kMsgMenuView, lobbyId, static_cast<uint8_t>(view.open ? 1 : 0),
			static_cast<int8_t>(view.cursor), static_cast<uint8_t>(view.rowCount) };

		int used = Append(packet, 0, &prefix, sizeof(prefix));
		used = Append(packet, used, view.title, strnlen(view.title, kTitleBytes - 1) + 1);

		for (int i = 0; i < view.rowCount; ++i)
		{
			const Row& row = view.rows[i];
			const uint16_t id = static_cast<uint16_t>(row.id);
			used = Append(packet, used, &id, sizeof(id));
			used = Append(packet, used, row.word, strnlen(row.word, kWordBytes - 1) + 1);
			used = Append(packet, used, row.value, strnlen(row.value, kValueBytes - 1) + 1);
		}

		return used;
	}

	class Reader
	{
	public:
		Reader(const uint8_t* data, int size)
			: m_data(data)
			, m_left(size)
		{
		}

		bool Take(void* out, int size)
		{
			if (m_left < size)
				return false;

			memcpy(out, m_data, static_cast<size_t>(size));
			Skip(size);
			return true;
		}

		bool TakeText(char* out, int capacity)
		{
			const int length = static_cast<int>(strnlen(reinterpret_cast<const char*>(m_data),
				static_cast<size_t>(m_left)));

			return length < m_left && length < capacity && Take(out, length + 1);
		}

		bool IsEmpty() const
		{
			return m_left == 0;
		}

	private:
		void Skip(int size)
		{
			m_data += size;
			m_left -= size;
		}

		const uint8_t* m_data;
		int m_left;
	};

	inline bool IsView(const uint8_t* data, int size)
	{
		return size >= static_cast<int>(sizeof(Prefix)) &&
			data[offsetof(Prefix, msgType)] == OnlineTrainingProtocol::kMsgMenuView;
	}

	inline bool Decode(const uint8_t* data, int size, uint64_t lobbyId, View& out)
	{
		Reader reader(data, size);
		Prefix prefix = {};

		if (!IsView(data, size) || !reader.Take(&prefix, sizeof(prefix)) ||
			!OnlineTrainingProtocol::IsTrainingHeader(prefix.header) || prefix.lobbyId != lobbyId ||
			prefix.rowCount > kMaxRows || prefix.cursor < kNoRow || prefix.cursor >= kMaxRows)
			return false;

		View view = {};
		view.open = prefix.open != 0;
		view.cursor = prefix.cursor;
		view.rowCount = prefix.rowCount;

		if (!reader.TakeText(view.title, kTitleBytes))
			return false;

		for (int i = 0; i < view.rowCount; ++i)
		{
			uint16_t id = 0;
			if (!reader.Take(&id, sizeof(id)) || !reader.TakeText(view.rows[i].word, kWordBytes) ||
				!reader.TakeText(view.rows[i].value, kValueBytes))
				return false;

			view.rows[i].id = id;
		}

		if (!reader.IsEmpty())
			return false;

		out = view;
		return true;
	}
}
