#pragma once

namespace CharaSwitch
{
	enum class Wait
	{
		None,
		Passing,
		ForOther
	};

	bool Install();
	Wait Waiting();
}
