#pragma once

namespace RematchFightersRule
{
	struct Fighter
	{
		int character;
		int colour;

		bool operator==(const Fighter& other) const
		{
			return character == other.character && colour == other.colour;
		}
	};

	struct Fighters
	{
		Fighter sides[2];

		bool operator==(const Fighters& other) const
		{
			return sides[0] == other.sides[0] && sides[1] == other.sides[1];
		}
	};

	enum class Verdict
	{
		Keep,
		Reload,
		OutOfDate
	};

	class Loaded
	{
	public:
		Verdict Judge(const Fighters& next, bool everyoneReloads) const;
		void Remember(const Fighters& fighters);
		void Forget();
		bool IsForgotten() const;

	private:
		Fighters m_fighters = {};
		bool m_known = false;
		bool m_forgotten = false;
	};
}
