// Test only (+SplitTestMenu 1 under the test runner): change the layout the way a player does,
// through the game's own menu key handler, without sending input to the desktop.
// Opens Options > Display, moves down to the Splitscreen row, presses Right, then Back.
#pragma once
#include <windows.h>

namespace SplitTestMenu
{
	static DWORD s_nStart;
	static int s_nStep;

	static void Update(CScreenMgr* pMgr)
	{
		if (!::SplitTestEnv("FEAR_SPLIT_LOG", NULL, 0) || !GetConsoleInt("SplitTestMenu", 0)) return;
		if (!s_nStart) s_nStart = GetTickCount();
		const DWORD t = GetTickCount() - s_nStart;
		if (s_nStep == 0 && t > 8000)
		{
			pMgr->SetCurrentScreen(SCREEN_ID_DISPLAY);
			++s_nStep;
		}
		else if (s_nStep == 1 && t > 10000)
		{
			pMgr->HandleKeyDown(VK_DOWN, 0);
			++s_nStep;
		}
		else if (s_nStep == 2 && t > 18000)
		{
			pMgr->HandleKeyDown(VK_RIGHT, 0);
			++s_nStep;
		}
		else if (s_nStep == 3 && t > 26000)
		{
			pMgr->HandleKeyDown(VK_ESCAPE, 0);
			++s_nStep;
		}
	}
}
