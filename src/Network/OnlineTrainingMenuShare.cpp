#include "Network/OnlineTrainingMenuShare.h"

#include "Game/Menus/TrainingMenu.h"
#include "Network/ModChannel.h"
#include "Network/OnlineTrainingMenuPacer.h"

#include <Windows.h>

#include <cstdio>

namespace {

using OnlineTrainingMenuView::View;

constexpr DWORD kViewTtlMs = 500;
constexpr DWORD kPeerTimeoutMs = 3000;

static_assert(TrainingMenu::kShownRows == OnlineTrainingMenuView::kMaxRows,
	"the packet carries one screen of the menu");

OnlineTrainingMenuPacer g_pacer;
View g_peer = {};
DWORD g_peerHeardMs = 0;

void CopyPage(const TrainingMenu::ShownPage& page, View& out)
{
	out.open = true;
	out.cursor = page.cursor;
	out.rowCount = page.rowCount;
	strncpy_s(out.title, page.title, _TRUNCATE);

	for (int i = 0; i < page.rowCount; ++i)
	{
		const TrainingMenu::ShownRow& row = page.rows[i];
		out.rows[i].id = row.id;
		strncpy_s(out.rows[i].word, row.word, _TRUNCATE);

		if (row.value != nullptr)
			strncpy_s(out.rows[i].value, row.value, _TRUNCATE);
		else if (row.number != TrainingMenu::kNoValue)
			sprintf_s(out.rows[i].value, "%d", row.number);
	}
}

}

void OnlineTrainingMenuShare::Reset()
{
	g_pacer = {};
	g_peer = {};
}

void OnlineTrainingMenuShare::Receive(const uint8_t* data, int size, uint64_t lobby)
{
	if (OnlineTrainingMenuView::Decode(data, size, lobby, g_peer))
		g_peerHeardMs = GetTickCount();
}

void OnlineTrainingMenuShare::OnFrame(uint64_t peer, uint64_t lobby)
{
	void* const menu = TrainingMenu::LiveMenu();
	View mine = {};
	TrainingMenu::ShownPage page = {};

	if (TrainingMenu::ReadShownPage(menu, page))
		CopyPage(page, mine);

	if (peer == 0 || lobby == 0 || !g_pacer.ShouldSend(mine, GetTickCount()))
		return;

	uint8_t packet[OnlineTrainingMenuView::kMaxPacketBytes] = {};
	const int size = OnlineTrainingMenuView::Encode(mine, lobby, packet, sizeof(packet));

	if (size > 0)
		ModChannel::SendDirectTo(peer, packet, size, kViewTtlMs, "online training menu");
}

const View* OnlineTrainingMenuShare::PeerMenu()
{
	return g_peer.open && GetTickCount() - g_peerHeardMs < kPeerTimeoutMs ? &g_peer : nullptr;
}
