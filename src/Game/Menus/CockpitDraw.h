#pragma once

namespace CockpitDraw
{
	class IDrawer
	{
	public:
		virtual ~IDrawer() = default;

		virtual void Draw() = 0;
	};

	bool Install(IDrawer* drawer);
}
