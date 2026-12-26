#pragma once

namespace CharaSwitchRule
{
	struct PatchInfo
	{
		bool active;
		bool uni2;
		int version;
	};

	struct Menu
	{
		bool room;
		bool seated;
		bool everyoneReloads;
		int items;
	};

	constexpr int kStockItems = 2;

	bool ShouldOffer(const Menu& menu, const PatchInfo& patch, int newestOfficial);

	struct Room
	{
		bool idle;
		bool rematch;
		bool bothReady;
		bool asking;
		bool away;
	};

	enum class Action
	{
		None,
		OpenSelect,
		Finish
	};

	class Flow
	{
	public:
		void Want();
		void Cancel();
		bool IsActive() const;
		Action Step(const Room& room);

	private:
		enum class Stage
		{
			Off,
			Wanted,
			Asked
		};

		Action Finish();
		Action Ask(const Room& room);

		Stage m_stage = Stage::Off;
	};
}
