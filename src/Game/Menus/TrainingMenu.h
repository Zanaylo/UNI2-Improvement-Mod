#pragma once

#include "Game/Menus/MenuInput.h"

#include <cstdint>

namespace TrainingMenu
{
	constexpr int kNoValue = -1;
	constexpr int kMaxChoices = 8;
	constexpr int kMaxItems = 16;

	struct PageSpec
	{
		const char* title;
		const char* info;
	};

	struct ItemSpec
	{
		int id;
		const char* word;
		const char* info;
		const char* const* choices;
		int choiceCount;
		int value;
		bool action;
	};

	struct GameRowSpec
	{
		int id;
		const char* word;
		const char* info;
	};

	class IClient
	{
	public:
		virtual ~IClient() = default;

		virtual PageSpec Page() const = 0;
		virtual int ItemCount() const = 0;
		virtual ItemSpec Item(int index) const = 0;

		virtual void BeforeUpdate() = 0;
		virtual void AfterUpdate() = 0;

		virtual bool OnOpenPicker(int id) = 0;
		virtual bool OnConfirm(int id) = 0;

		virtual int GameRowCount() const { return 0; }
		virtual GameRowSpec GameRow(int) const { return {}; }
		virtual bool OnConfirmGameRow(int) { return false; }
		virtual unsigned HiddenGamePages() const { return 0; }
	};

	class IModal
	{
	public:
		virtual ~IModal() = default;

		virtual bool IsOpen() const = 0;
		virtual void Close() = 0;
		virtual void Update(const MenuInput::State& input) = 0;
	};

	constexpr int kShownRows = 12;

	struct ShownRow
	{
		int id;
		const char* word;
		const char* value;
		int number;
	};

	struct ShownPage
	{
		const char* title;
		int cursor;
		int rowCount;
		ShownRow rows[kShownRows];
	};

	bool Install(IClient* client);
	bool RegisterPage(IClient* client);

	void OpenModal(IModal* modal);
	bool CloseWithAction(int actionId);
	void RequestReloadFromGlobals();

	int GetValue(int id);
	bool SetValue(int id, int value);
	bool SetItemColour(int id, uint32_t colour);
	bool SetItemWord(int id, const char* word);
	bool LabelItem(int id, const char* word, const char* info);

	void* LiveMenu();
	bool ReadChoice(void* menu, int id, int& value);
	bool WriteChoice(void* menu, int id, int value);
	bool PickRandomChoice(void* menu, int id, int& value);
	bool ReadShownPage(void* menu, ShownPage& out);
	bool ShowsNativeRows(void* menu);

	bool IsActive();
	bool IsHeld();

	const char* StatusText();
}
