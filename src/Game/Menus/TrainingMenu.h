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
	};

	class IModal
	{
	public:
		virtual ~IModal() = default;

		virtual bool IsOpen() const = 0;
		virtual void Close() = 0;
		virtual void Update(const MenuInput::State& input) = 0;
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

	bool IsActive();
	bool IsHeld();

	const char* StatusText();
}
