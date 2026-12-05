// Both controllers drive the game's menus, see SplitMenu.inl.
#pragma once

namespace SplitPad { struct Raw; }

namespace SplitMenu
{
	// Once a frame, before the bindings are read.
	void Update();
	// The pad as gameplay may see it: nothing while a menu is up or the game is in the background,
	// and a button that worked a menu doesn't count again until it has been let go.
	bool Read(int nSlot, SplitPad::Raw& raw);
}
