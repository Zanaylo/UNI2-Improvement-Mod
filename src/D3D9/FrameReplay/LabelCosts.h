#pragma once

namespace FrameReplay
{
	struct LabelCost
	{
		static constexpr int kLabelSize = 64;

		char label[kLabelSize];
		double milliseconds;
		int draws;
	};

	class LabelCosts
	{
	public:
		static constexpr int kMostLabels = 48;

		void Add(const char* label, double milliseconds);
		void SortByCost();
		void Reset() { m_count = 0; }
		int Count() const { return m_count; }
		const LabelCost& At(int index) const { return m_costs[index]; }

	private:
		LabelCost& Find(const char* label);

		LabelCost m_costs[kMostLabels] = {};
		int m_count = 0;
	};
}
