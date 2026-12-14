#pragma once

namespace CharaTables
{
	struct Move
	{
		unsigned int command;
		const char* notation;
	};

	const char* Name(int chara);

	const char* MoveName(int chara, unsigned int command);

	const Move* Moves(int chara, int& outCount);

	int GetCharaCount();
}
