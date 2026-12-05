// Player 1's controller, fed into FEAR's command layer next to keyboard and mouse.
#pragma once

namespace SplitP1
{
	void Poll();					// once per CBindMgr::Update
	bool IsOn(unsigned nCommand);
	float Value(unsigned nCommand);
	unsigned NumCommands();			// command state needed, whatever is bound
}
