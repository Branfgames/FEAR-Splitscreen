// Controllers in menus. Included once, in GameClientShell.cpp.
//
// The presses become the keys FEAR's menus already handle, through the game's own key entry points
// (no input is sent to Windows): D-pad or left stick = arrows, A = Return, B = Escape, Start = pause.
// This polls by itself: CBindMgr stops updating while menus are up.
#include "SplitMenu.h"
#include "SplitPad.h"
#include <stdio.h>

namespace SplitMenu
{
	enum { kPlayers = 2 };
	const DWORD kRepeatAfter = 400, kRepeatEvery = 120;
	const int kStickOn = 19000, kStickOff = 12000;

	struct Pad
	{
		WORD nLast;			// buttons down last frame
		WORD nEaten;		// used on a menu, hidden from gameplay until released
		int nArrow;			// the arrow key held, or 0
		bool bStick;		// and whether the stick is holding it
		DWORD nRepeatAt;
	};

	static Pad s_aPad[kPlayers];
	static VarTrack s_aSlot[kPlayers];
	static VarTrack s_vtBot, s_vtScript;
	static bool s_bInit, s_bWasMenu;
	static char s_szLog[MAX_PATH];
	static DWORD s_nScriptStart;

	static void Init()
	{
		if (s_bInit)
			return;
		s_bInit = true;
		s_aSlot[0].Init(g_pLTClient, "SplitPad1", NULL, 0.0f);
		s_aSlot[1].Init(g_pLTClient, "SplitPad2", NULL, 1.0f);
		s_vtBot.Init(g_pLTClient, "SplitBot", NULL, 0.0f);
		s_vtScript.Init(g_pLTClient, "SplitMenuScript", "", 0.0f);
		if (!SplitTestEnv("FEAR_SPLIT_LOG", s_szLog, MAX_PATH))
			s_szLog[0] = 0;
		s_nScriptStart = GetTickCount();
	}

	static void Log(const char* fmt, int a, int b = 0, int c = 0, int d = 0)
	{
		if (!s_szLog[0])
			return;
		if (FILE* f = fopen(s_szLog, "a"))
		{
			fprintf(f, fmt, a, b, c, d);
			fclose(f);
		}
	}

	static const char* Script()
	{
		const char* psz = s_szLog[0] ? s_vtScript.GetStr("") : NULL;
		return psz && psz[0] ? psz : NULL;
	}

	// Test runs, +SplitMenuScript: one character per second, '.' = nothing.
	// Player 1: u d l r a b s, U D L R = left stick, h = D-pad down held, y = Y, f = stick held forward.
	// Player 2: A B S. And k = lethal damage to player 1, to reach the death screen.
	static void ReadScript(const char* psz, int nPlayer, SplitPad::Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		const DWORD t = GetTickCount() - s_nScriptStart;
		if (t / 1000 >= strlen(psz))
			return;
		const char c = psz[t / 1000];
		const bool bTap = t % 1000 < 180;
		if (nPlayer == 1)
		{
			if (!bTap) return;
			if (c == 'A') raw.nButtons = SplitPad::kA;
			if (c == 'B') raw.nButtons = SplitPad::kB;
			if (c == 'S') raw.nButtons = SplitPad::kStart;
			return;
		}
		if (c == 'h') raw.nButtons = SplitPad::kDown;
		if (c == 'f') raw.nLY = 32767;
		if (!bTap) return;
		switch (c)
		{
		case 'u': raw.nButtons = SplitPad::kUp; break;
		case 'd': raw.nButtons = SplitPad::kDown; break;
		case 'l': raw.nButtons = SplitPad::kLeft; break;
		case 'r': raw.nButtons = SplitPad::kRight; break;
		case 'a': raw.nButtons = SplitPad::kA; break;
		case 'b': raw.nButtons = SplitPad::kB; break;
		case 's': raw.nButtons = SplitPad::kStart; break;
		case 'y': raw.nButtons = SplitPad::kY; break;
		case 'U': raw.nLY = 32767; break;
		case 'D': raw.nLY = -32767; break;
		case 'L': raw.nLX = -32767; break;
		case 'R': raw.nLX = 32767; break;
		}
	}

	static bool ReadSource(int nPlayer, SplitPad::Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		if (const char* psz = Script())
		{
			ReadScript(psz, nPlayer, raw);
			return true;
		}
		// Other test runs never read the real pads: a nudged controller mustn't fail a test.
		if (s_szLog[0] && s_vtBot.GetFloat() != 0.0f)
		{
			// The mission briefing a level opens (Intro's car ride) waits for a press: bots press pad
			// 1's A once a second there, through the same path as a real pad.
			if (nPlayer == 0 && g_pInterfaceMgr && g_pInterfaceMgr->GetGameState() == GS_MENU &&
				g_pInterfaceMgr->GetUserMenuMgr().GetCurrentMenuID() == MENU_ID_MISSION &&
				GetTickCount() % 1000 < 180)
				raw.nButtons = SplitPad::kA;
			return false;
		}
		const bool bConnected = SplitPad::ReadDevice((int)s_aSlot[nPlayer].GetFloat(), raw);
		// Controllers keep reporting when the game is in the background: ignore them then.
		DWORD nPid = 0;
		GetWindowThreadProcessId(GetForegroundWindow(), &nPid);
		if (nPid != GetCurrentProcessId())
			memset(&raw, 0, sizeof(raw));
		return bConnected;
	}

	static bool IsDead()
	{
		return g_pPlayerMgr && g_pPlayerMgr->IsPlayerInWorld() && !g_pPlayerMgr->IsPlayerAlive();
	}

	static bool IsCinematic()
	{
		return g_pPlayerMgr && g_pPlayerMgr->GetPlayerCamera() &&
			g_pPlayerMgr->GetPlayerCamera()->GetCameraMode() == CPlayerCamera::kCM_Cinematic;
	}

	static bool InMenu()
	{
		if (!g_pInterfaceMgr)
			return false;
		return g_pInterfaceMgr->GetGameState() != GS_PLAYING || g_pInterfaceMgr->IsMessageBoxVisible() ||
			IsDead();
	}

	static void Tap(int nKey, int nPlayer)
	{
		const int nState = (int)g_pInterfaceMgr->GetGameState();
		IClientShell* pShell = (IClientShell*)g_pGameClientShell;
		const bool bBox = g_pInterfaceMgr->IsMessageBoxVisible();
		pShell->OnKeyDown(nKey, 1);
		// The pause menu closes on key up, so a popup's Escape mustn't send one to the menu behind it.
		if (!(bBox && nKey == VK_ESCAPE))
			pShell->OnKeyUp(nKey);
		Log("menu t=%d ", (int)(GetTickCount() - s_nScriptStart));
		Log("key=%d player=%d state=%d->%d", nKey, nPlayer + 1, nState, (int)g_pInterfaceMgr->GetGameState());
		Log(" screen=%d box=%d dead=%d\n", (int)g_pInterfaceMgr->GetScreenMgr()->GetCurrentScreenID(),
			g_pInterfaceMgr->IsMessageBoxVisible(), IsDead());
	}

	static int Arrow(Pad& pad, const SplitPad::Raw& raw, bool& bStick)
	{
		bStick = false;
		if (raw.nButtons & SplitPad::kUp) return VK_UP;
		if (raw.nButtons & SplitPad::kDown) return VK_DOWN;
		if (raw.nButtons & SplitPad::kLeft) return VK_LEFT;
		if (raw.nButtons & SplitPad::kRight) return VK_RIGHT;
		const int x = raw.nLX, y = raw.nLY;
		const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
		if ((ax > ay ? ax : ay) < (pad.bStick ? kStickOff : kStickOn))
			return 0;
		bStick = true;
		if (ax > ay)
			return x < 0 ? VK_LEFT : VK_RIGHT;
		return y > 0 ? VK_UP : VK_DOWN;
	}

	void Update()
	{
		Init();
		if (!g_pInterfaceMgr || !g_pGameClientShell)
			return;
		const DWORD nNow = GetTickCount();
		if (const char* psz = Script())
		{
			static DWORD s_nDone = 0xFFFFFFFF;
			const DWORD nAt = (nNow - s_nScriptStart) / 1000;
			if (nAt != s_nDone && nAt < strlen(psz) && psz[nAt] == 'k' && g_pLTClient->IsConnected())
			{
				s_nDone = nAt;
				CAutoMessage cMsg;
				cMsg.Writeuint8(MID_DO_DAMAGE);
				cMsg.WriteString("Player");
				cMsg.Writefloat(100000.0f);
				g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
				Log("menu test damage t=%d\n", (int)nAt);
			}
		}
		for (int i = 0; i < kPlayers; ++i)
		{
			Pad& pad = s_aPad[i];
			SplitPad::Raw raw;
			ReadSource(i, raw);
			const WORD nPressed = (WORD)(raw.nButtons & ~pad.nLast);
			pad.nLast = raw.nButtons;
			pad.nEaten &= raw.nButtons;

			// Look again for each player: the other one may just have opened or closed the menu.
			const bool bMenu = InMenu();
			bool bStick;
			const int nArrow = Arrow(pad, raw, bStick);
			const bool bNewArrow = nArrow && nArrow != pad.nArrow;
			if (nArrow != pad.nArrow)
				pad.nRepeatAt = nNow + kRepeatAfter;
			pad.nArrow = nArrow;
			pad.bStick = bStick;

			const GameState eState = g_pInterfaceMgr->GetGameState();
			if (!bMenu)
			{
				if (nPressed & SplitPad::kStart)
				{
					pad.nEaten |= raw.nButtons;
					Tap(VK_ESCAPE, i);
				}
				else if ((nPressed & SplitPad::kA) && IsCinematic())
				{
					pad.nEaten |= SplitPad::kA;
					Tap(VK_SPACE, i);
				}
				continue;
			}

			pad.nEaten |= raw.nButtons;
			// Escape while loading cancels the load, and there is nothing to choose.
			if (eState == GS_LOADINGLEVEL && !g_pInterfaceMgr->IsMessageBoxVisible())
				continue;

			// The mission briefing closes on "any key", which Return never reaches (CMenuMgr gives
			// Return to OnEnter): A sends Space there.
			if (nPressed & SplitPad::kA)
				Tap(g_pInterfaceMgr->GetUserMenuMgr().GetCurrentMenuID() == MENU_ID_MISSION ? VK_SPACE : VK_RETURN, i);
			else if (nPressed & SplitPad::kB)
				Tap(VK_ESCAPE, i);
			else if (nPressed & SplitPad::kStart)
				Tap(eState == GS_MENU ? VK_ESCAPE : VK_RETURN, i);
			else if (nArrow && (eState == GS_SCREEN || eState == GS_MENU || g_pInterfaceMgr->IsMessageBoxVisible()))
			{
				// Only where arrows move a selection: elsewhere any key skips or dismisses.
				if (bNewArrow)
					Tap(nArrow, i);
				else if ((int)(nNow - pad.nRepeatAt) >= 0)
				{
					pad.nRepeatAt = nNow + kRepeatEvery;
					Tap(nArrow, i);
				}
			}
		}

		const bool bMenu = InMenu();
		if (bMenu != s_bWasMenu)
		{
			s_bWasMenu = bMenu;
			Log("menu active=%d state=%d screen=%d\n", bMenu, (int)g_pInterfaceMgr->GetGameState(),
				(int)g_pInterfaceMgr->GetScreenMgr()->GetCurrentScreenID());
		}
	}

	bool Read(int nSlot, SplitPad::Raw& raw)
	{
		Init();
		for (int i = 0; i < kPlayers; ++i)
		{
			if ((int)s_aSlot[i].GetFloat() != nSlot)
				continue;
			const bool bConnected = ReadSource(i, raw);
			if (InMenu())
				memset(&raw, 0, sizeof(raw));
			else
				raw.nButtons &= ~s_aPad[i].nEaten;
			if (Script())
			{
				// Tests check that no press that worked a menu shows up here.
				static int s_aPassed[kPlayers];
				const int nPassed = raw.nButtons | (raw.nLY ? 0x10000 : 0);
				if (nPassed != s_aPassed[i])
				{
					s_aPassed[i] = nPassed;
					Log("gameplay t=%d player=%d input=%x\n", (int)(GetTickCount() - s_nScriptStart), i + 1, nPassed);
				}
			}
			return bConnected;
		}
		// A slot that is neither player's.
		memset(&raw, 0, sizeof(raw));
		return false;
	}
}
