#pragma once

#include "Addons/AddonManager.h"
#include "Core/AsyncFileDialog.h"
#include "Game/Files/ModPacks.h"
#include "Overlay/Panels/AddonDetails.h"
#include "Overlay/Panels/ModDetails.h"
#include "Overlay/Panels/ModProfileBar.h"
#include "Overlay/Widgets/CoverArt.h"

#include <imgui.h>

#include <string>
#include <vector>

class ModsPanel
{
public:
	void Draw();
	void OnClosed();

private:
	enum class Pick
	{
		None,
		Mod,
		Addon,
	};

	void EnsureDropConsumer();
	void TakeInstalls();
	void Install(const std::string& source);

	void DrawTools();
	void DrawListTools();
	void ProcessQueue();
	void DrawList(const ImVec2& size);
	void DrawUserRow(float textWidth);
	void DrawRow(int index, float textWidth);
	void DrawRowBadges(const ModPacks::Pack& pack);
	void DrawRowMenu(int index, const ModPacks::Pack& pack);
	void DrawAddons(float textWidth);
	void DrawAddonRow(int index, const AddonManager::Record& record, float textWidth);
	void DrawAddonMenu(const AddonManager::Record& record);
	void DrawDragAndDrop(int index, const ModPacks::Pack& pack);
	void DrawRemovePopup();
	void ApplyMove();
	void DrawDetails();
	void DrawFooter();
	void DrawHelp();

	bool Matches(const ModPacks::Pack& pack) const;
	bool MatchesAddon(const AddonManager::Record& record) const;
	int SelectedIndex() const;
	int IndexOfId(const std::string& id) const;
	void MarkChanged();

	AsyncFileDialog m_zipDialog;
	AsyncFileDialog m_folderDialog;
	CoverArt m_art;
	ModDetails m_details;
	AddonDetails m_addonDetails;
	ModProfileBar m_profiles;
	ImGuiTextFilter m_search;
	Pick m_pick = Pick::None;
	std::string m_selected;
	std::string m_removeId;
	std::string m_removeName;
	std::vector<std::string> m_queue;
	char m_status[192] = {};
	int m_moveFrom = -1;
	int m_moveTo = -1;
	bool m_openRemove = false;
	bool m_dirty = false;
	bool m_changed = false;
	bool m_dropRegistered = false;
};
