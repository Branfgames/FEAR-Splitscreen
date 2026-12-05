// Player 1's controller. Included once, at the end of BindMgr.cpp.
//
// The stock game binds no controller on PC, so nothing doubles up. Buttons become ordinary
// commands and the right stick uses FEAR's own stick-aim path (PITCH/YAW_ACCEL), so weapons,
// slow-mo, ladders and sensitivity settings all behave as stock.
#include "SplitP1.h"
#include "SplitPad.h"
#include "SplitMenu.h"
#include "SplitSeatClient.h"
#include "CommandIDs.h"
#include "VarTrack.h"
#include "MsgIds.h"
#include "GameClientShell.h"
#include "MissionMgr.h"
#include "ClientWeaponMgr.h"
#include "ClientWeapon.h"
#include "PlayerMgr.h"
#include "PlayerCamera.h"
#include "LTEulerAngles.h"
#include <stdio.h>

namespace SplitP1
{
	struct Map
	{
		WORD nButton;
		unsigned nCommand;
	};

	static const Map kMap[] =
	{
		{ SplitPad::kA, COMMAND_ID_JUMP },
		{ SplitPad::kB, COMMAND_ID_DUCK },
		{ SplitPad::kX, COMMAND_ID_RELOAD },
		{ SplitPad::kX, COMMAND_ID_ACTIVATE },
		{ SplitPad::kLB, COMMAND_ID_THROW_GRENADE },
		{ SplitPad::kRB, COMMAND_ID_SLOWMO },
		{ SplitPad::kRThumb, COMMAND_ID_ALT_FIRING },	// melee
		{ SplitPad::kUp, COMMAND_ID_FLASHLIGHT },
		{ SplitPad::kDown, COMMAND_ID_MEDKIT },
		{ SplitPad::kBack, COMMAND_ID_NEXT_GRENADE },
	};
	const BYTE kTrigger = 60;
	const float kWalkBelow = 0.7f;

	static VarTrack s_vtPad, s_vtBot;
	static bool s_bInit;
	static char s_szLog[MAX_PATH];
	static SplitPad::State s_Pad;
	static SplitPad::LeanState s_Lean;
	static int s_nLean;
	static WORD s_nLastButtons;
	static bool s_bFire, s_bAim;
	// Y: a tap is the next weapon (on release), held for kDropHold the stock "drop weapon" (owner's
	// choice, 2026-11-27). Each is on for one poll, as a key press would be.
	const DWORD kDropHoldMS = 500;
	static DWORD s_nYDownAt;
	static bool s_bYDown, s_bYDropped, s_bNextPulse, s_bDropPulse;
	static float s_fAge;
	static DWORD s_nLastTick;

	// Test runs (+SplitBot 2): player 1 gets a script of their own while player 2 runs theirs.
	static const char* P1Script(float t, SplitPad::Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		if (t < 2.0f)  return "idle";
		if (t < 3.0f)  { raw.nLY = 32767; return "forward"; }
		if (t < 4.0f)  return "stop";
		if (t < 4.4f)  { raw.nRX = 32767; return "turn"; }
		if (t < 5.0f)  return "settle";
		if (t < 5.4f)  { raw.nRT = 255; return "fire"; }
		if (t < 6.5f)  return "after-fire";
		if (t < 7.5f)  { raw.nButtons = SplitPad::kB; return "crouch"; }
		if (t < 7.7f)  { raw.nButtons = SplitPad::kA; return "stand-press"; }
		if (t < 8.5f)  return "stand";
		if (t < 9.5f)  { raw.nLY = -32768; return "backward"; }
		return "done";
	}

	// Test runs (+SplitBot 26): after player 2's runs, player 1 runs forward, then runs while turning,
	// with player 2 watching.
	static const char* P1RunScript(float t, SplitPad::Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		if (t < 22.0f) return "p1-wait";
		// "Straight ahead" as a thumb pushes it: a little sideways in it (about 6 degrees).
		if (t < 24.0f) { raw.nLY = 32767; raw.nLX = 3500; return "p1-run-forward"; }
		if (t < 26.5f) { raw.nLY = 32767; raw.nRX = 16000; return "p1-run-turning"; }
		if (t >= 34.0f && t < 34.2f) { raw.nButtons = SplitPad::kY; return "p1-tap-y"; }	// next weapon
		if (t >= 36.0f && t < 37.0f) { raw.nButtons = SplitPad::kY; return "p1-hold-y"; }	// drop it
		// Pick it up again (owner: a gun picked up again didn't show in player 1's hands for player 2).
		if (t >= 37.5f && t < 38.3f) { raw.nRY = -24000; return "p1-look-down"; }
		if (t >= 38.5f && t < 38.7f) { raw.nButtons = SplitPad::kX; return "p1-pick-up"; }
		if (t >= 39.5f && t < 40.3f) { raw.nRY = 24000; return "p1-look-up"; }
		return "p1-done";
	}

	// Test runs, +SplitBot 28 (screenshots): player 1 turns to the enemy player 2's script picked, with
	// the right stick as a thumb would, and fires between player 2's bursts.
	static const char* P1ShotScript(float t, SplitPad::Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		if (t >= 3.0f && t < 3.2f)
		{
			raw.nButtons = SplitPad::kY;		// to the test rifle (FEAR_SPLIT_SHOTS)
			return "p1shot-rifle";
		}
		LTVector vAt;
		if (!SplitSeats::TestShotTarget(vAt) || !g_pPlayerMgr || !g_pPlayerMgr->GetPlayerCamera())
			return "p1shot-wait";
		if (t >= 24.0f && t < 24.2f)
			raw.nButtons = SplitPad::kRB;		// one slow-mo

		CPlayerCamera* pCam = g_pPlayerMgr->GetPlayerCamera();
		LTVector vDir = vAt - pCam->GetCameraPos();
		if (vDir.MagSqr() < 1.0f)
			return "p1shot-wait";
		vDir.Normalize();
		const EulerAngles e = Eul_FromQuat(pCam->GetCameraRotation(), EulOrdYXZr);
		float fYawErr = atan2f(vDir.x, vDir.z) - e.x;
		while (fYawErr > MATH_PI) fYawErr -= MATH_TWOPI;
		while (fYawErr < -MATH_PI) fYawErr += MATH_TWOPI;
		const float fPitchErr = -asinf(LTCLAMP(vDir.y, -1.0f, 1.0f)) - e.y;
		const float kDead = 8800.0f;
		if (fabsf(fYawErr) > 0.02f)
			raw.nRX = (SHORT)((fYawErr > 0.0f ? 1.0f : -1.0f) * (kDead + (32767.0f - kDead) * LTMIN(1.0f, fabsf(fYawErr) / 0.6f)));
		if (fabsf(fPitchErr) > 0.02f)
			raw.nRY = (SHORT)((fPitchErr > 0.0f ? -1.0f : 1.0f) * (kDead + (32767.0f - kDead) * LTMIN(1.0f, fabsf(fPitchErr) / 0.6f)));
		if (fabsf(fYawErr) < 0.15f && fmod(t, 1.6f) >= 0.8f)
			raw.nRT = 255;
		return "p1shot-fight";
	}

	// Test runs: +SplitBot 3 quicksaves then quickloads, +SplitBot 4 exits to the next level.
	static void RunScenario(int nBot, float t)
	{
		static int s_nDone = 0;
		const char* pszDid = NULL;
		if (nBot == 3)
		{
			if (t >= 4.0f && s_nDone < 1)
			{
				s_nDone = 1;
				pszDid = "quicksave";
				((IClientShell*)g_pGameClientShell)->OnKeyUp(VK_F5);	// what the F5 key calls
			}
			else if (t >= 12.0f && s_nDone < 2)
			{
				s_nDone = 2;
				pszDid = g_pMissionMgr->StartGameFromContinue() ? "quickload" : "quickload FAILED";
			}
		}
		else if (nBot == 4 && t >= 4.0f && !s_nDone)
		{
			s_nDone = 1;
			pszDid = "exitlevel";
			CAutoMessage cMsg;
			cMsg.Writeuint8(MID_CONSOLE_TRIGGER);
			cMsg.WriteString("Player");
			cMsg.WriteString("ExitLevel");
			g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
		}
		if (pszDid)
		{
			if (FILE* f = fopen(s_szLog, "a"))
			{
				fprintf(f, "scenario %s\n", pszDid);
				fclose(f);
			}
		}
	}

	void Poll()
	{
		if (!s_bInit)
		{
			s_bInit = true;
			s_vtPad.Init(g_pLTClient, "SplitPad1", NULL, 0.0f);		// XInput slot of player 1
			s_vtBot.Init(g_pLTClient, "SplitBot", NULL, 0.0f);
			if (!SplitTestEnv("FEAR_SPLIT_LOG", s_szLog, MAX_PATH))
				s_szLog[0] = 0;
		}

		SplitPad::Raw raw;
		bool bConnected;
		const DWORD nNow = GetTickCount();
		if (s_szLog[0] && s_vtBot.GetFloat() != 0.0f)
		{
			// A test run never reads the real pad: a nudged controller mustn't fail a test.
			memset(&raw, 0, sizeof(raw));
			bConnected = true;
			// The save and transition scenarios also run as a control without a player 2 (+SplitSeats 1).
			if (s_vtBot.GetFloat() >= 2.0f && (SplitSeats::WantsView() ||
					(s_vtBot.GetFloat() >= 3.0f && !SplitSeats::IsActive())))
			{
				if (s_nLastTick && nNow - s_nLastTick < 200)
					s_fAge += (nNow - s_nLastTick) * 0.001f;
				s_nLastTick = nNow;
				const int nBot = (int)s_vtBot.GetFloat();
				const char* pszPhase = "scenario";
				if (nBot == 2)
					pszPhase = P1Script(s_fAge, raw);
				else if (nBot == 26)
					pszPhase = P1RunScript(s_fAge, raw);
				else if (nBot == 28)
					pszPhase = P1ShotScript(s_fAge, raw);
				else if (nBot == 9)
					pszPhase = SplitPad::RateScript(s_fAge, raw);
				else if (nBot == 5)
					pszPhase = SplitPad::PoseScript(s_fAge, 1, raw);
				else
					RunScenario(nBot, s_fAge);
				static const char* s_pszLast = NULL;
				if (pszPhase != s_pszLast)
				{
					s_pszLast = pszPhase;
					if (FILE* f = fopen(s_szLog, "a"))
					{
						CClientWeapon* pWpn = g_pClientWeaponMgr->GetCurrentClientWeapon();
						fprintf(f, "p1bot t=%.2f phase=%s weapon=%s\n", s_fAge, pszPhase,
							pWpn && pWpn->GetWeaponRecord() ? g_pWeaponDB->GetRecordName(pWpn->GetWeaponRecord()) : "none");
						fclose(f);
					}
				}
			}
		}
		else
		{
			bConnected = SplitMenu::Read((int)s_vtPad.GetFloat(), raw);
		}
		SplitPad::Convert(bConnected, raw, s_nLastButtons, s_Pad);
		s_nLean = SplitPad::Lean(s_Pad, s_Lean);
		s_bFire = bConnected && raw.nRT > kTrigger;
		s_bAim = bConnected && raw.nLT > kTrigger;

		s_bNextPulse = s_bDropPulse = false;
		const bool bY = bConnected && (s_Pad.nButtons & SplitPad::kY) != 0;
		if (bY && !s_bYDown)
		{
			s_nYDownAt = nNow;
			s_bYDropped = false;
		}
		else if (bY && !s_bYDropped && nNow - s_nYDownAt >= kDropHoldMS)
		{
			s_bYDropped = true;
			s_bDropPulse = true;
		}
		else if (!bY && s_bYDown && !s_bYDropped)
			s_bNextPulse = true;
		s_bYDown = bY;
	}

	bool IsOn(unsigned nCommand)
	{
		if (!s_Pad.bConnected)
			return false;
		switch (nCommand)
		{
		case COMMAND_ID_FIRING:
			return s_bFire;
		case COMMAND_ID_RELOAD:	// X beside a downed player 2 is the revive
			if (SplitSeats::PartnerNeedsRevive())
				return false;
			break;
		case COMMAND_ID_ZOOM_IN:
			return s_bAim;
		case COMMAND_ID_NEXT_WEAPON:
			return s_bNextPulse;
		case COMMAND_ID_DROPWEAPON:
			return s_bDropPulse;
		case COMMAND_ID_LEAN_LEFT:
			return s_nLean > 0;
		case COMMAND_ID_LEAN_RIGHT:
			return s_nLean < 0;
		case COMMAND_ID_RUN:	// in FEAR "run" held means walk
		{
			const float fSqr = s_Pad.fMoveX * s_Pad.fMoveX + s_Pad.fMoveY * s_Pad.fMoveY;
			return fSqr > 0.0f && fSqr < kWalkBelow * kWalkBelow;
		}
		}
		for (int i = 0; i < (int)(sizeof(kMap) / sizeof(kMap[0])); ++i)
		{
			if (kMap[i].nCommand == nCommand && (s_Pad.nButtons & kMap[i].nButton))
				return true;
		}
		return false;
	}

	float Value(unsigned nCommand)
	{
		if (!s_Pad.bConnected)
			return 0.0f;
		switch (nCommand)
		{
		case COMMAND_ID_FORWARD_AXIS:	return s_Pad.fMoveY;
		case COMMAND_ID_STRAFE_AXIS:	return s_Pad.fMoveX;
		case COMMAND_ID_YAW_ACCEL:		return s_Pad.fLookX;
		case COMMAND_ID_PITCH_ACCEL:	return -s_Pad.fLookY;
		}
		return 0.0f;
	}

	unsigned NumCommands()
	{
		return COMMAND_ID_FLASHLIGHT + 1;		// the highest command in kMap
	}
}
