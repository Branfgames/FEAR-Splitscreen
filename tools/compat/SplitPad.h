// Controller reading for local players. XInput is loaded at run time, so nothing new to link.
//
// FEAR's own input layer can't tell two identical pads apart, so each seat reads its pad here by
// XInput slot. A scripted pad (+SplitBot 1, test runs only) replaces the device for automated
// tests: everything after the device read is the same code a real controller uses.
#pragma once
#include <windows.h>
#include <math.h>

namespace SplitPad
{
	enum Button
	{
		kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kStart = 0x0010, kBack = 0x0020,
		kLThumb = 0x0040, kRThumb = 0x0080, kLB = 0x0100, kRB = 0x0200,
		kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000,
	};

	// Same layout as XINPUT_STATE.
	struct Raw
	{
		DWORD nPacket;
		WORD nButtons;
		BYTE nLT, nRT;
		SHORT nLX, nLY, nRX, nRY;
	};

	struct State
	{
		bool bConnected;
		WORD nButtons, nPressed;	// held, and went down this frame
		float fMoveX, fMoveY, fLookX, fLookY;
		bool bFire, bAim;	// triggers
	};

	typedef DWORD (WINAPI *TGetState)(DWORD, Raw*);

	inline bool ReadDevice(int nSlot, Raw& raw)
	{
		static TGetState s_fn = NULL;
		static bool s_bTried = false;
		if (!s_bTried)
		{
			s_bTried = true;
			const char* aDlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
			for (int i = 0; i < 3 && !s_fn; ++i)
			{
				if (HMODULE h = LoadLibraryA(aDlls[i]))
					s_fn = (TGetState)GetProcAddress(h, "XInputGetState");
			}
		}
		memset(&raw, 0, sizeof(raw));
		if (!s_fn || nSlot < 0 || nSlot >= 4)
			return false;
		// Asking XInput about an empty slot costs milliseconds, so retry those only every 2 seconds.
		static DWORD s_aRetryAt[4];
		const DWORD nNow = GetTickCount();
		if (s_aRetryAt[nSlot] && (int)(nNow - s_aRetryAt[nSlot]) < 0)
			return false;
		if (s_fn((DWORD)nSlot, &raw) == ERROR_SUCCESS)
		{
			s_aRetryAt[nSlot] = 0;
			return true;
		}
		s_aRetryAt[nSlot] = (nNow + 2000) | 1;
		memset(&raw, 0, sizeof(raw));
		return false;
	}

	// The test timeline, in seconds since the seat appeared.
	inline const char* Script(float t, Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		if (t < 4.0f)  return "idle";
		if (t < 6.0f)  { raw.nLY = 32767; return "forward"; }
		if (t < 7.0f)  return "stop";
		if (t < 8.0f)  { raw.nRX = 32767; return "turn"; }
		if (t < 9.0f)  return "settle";
		if (t < 10.5f) { raw.nLX = -32767; return "strafe"; }
		if (t < 11.5f) return "before-jump";
		if (t < 11.7f) { raw.nButtons = kA; return "jump"; }
		if (t < 13.5f) return "land";
		if (t < 15.5f) { raw.nButtons = kB; return "crouch"; }
		if (t < 17.0f) { raw.nButtons = kB; raw.nLY = 32767; return "crouch-walk"; }
		if (t < 17.2f) { raw.nButtons = kA; return "stand-press"; }	// jump also ends a toggled crouch
		if (t < 18.5f) return "stand";
		if (t < 19.5f) { raw.nRY = 32767; return "look-up"; }
		if (t < 20.5f) { raw.nRY = -32767; return "look-down"; }
		if (t < 23.0f) { raw.nLY = -32768; return "backward"; }
		if (t < 24.0f) return "rest";
		if (t < 24.8f) { raw.nButtons = kBack; return "regroup"; }	// held: a tap is next grenade
		if (t < 26.0f) return "regrouped";
		// Step out in front of player 1 and turn round, so each is in the other's view.
		if (t < 26.7f) { raw.nLY = 32767; return "step-out"; }
		if (t < 27.2f) return "step-out-stop";
		if (t < 27.43f) { raw.nLX = -32767; return "step-across"; }
		if (t < 28.0f) return "step-across-stop";
		if (t < 28.92f) { raw.nRX = 32767; return "face-player1"; }
		if (t < 33.0f) return "facing";
		return "done";
	}

	// Radial dead zone, rescaled so that movement starts from zero at its edge.
	inline void Stick(SHORT nX, SHORT nY, float fDeadZone, float& fX, float& fY)
	{
		const float x = (float)nX, y = (float)nY;
		const float fMag = sqrtf(x * x + y * y);
		fX = fY = 0.0f;
		if (fMag <= fDeadZone)
			return;
		float fScale = (fMag - fDeadZone) / (32767.0f - fDeadZone);
		if (fScale > 1.0f)
			fScale = 1.0f;
		fX = x / fMag * fScale;
		fY = y / fMag * fScale;
	}

	// Test runs, +SplitBot 5: player 2 steps in front of player 1 and turns round, then both look
	// up and down, lean every way, crouch, and player 2 leans against whatever is to the left.
	inline const char* PoseScript(float t, int nPlayer, Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		if (t < 4.0f)
		{
			if (nPlayer == 2)
			{
				if (t >= 1.0f && t < 1.7f) raw.nLY = 32767;
				if (t >= 2.2f && t < 2.43f) raw.nLX = -32767;
				if (t >= 3.0f && t < 3.92f) raw.nRX = 32767;
			}
			return "pose-setup";
		}
		if (t < 5.0f)  return "pose-level";
		if (t < 25.0f)
		{
			// One looks up and down for 10 seconds while the other stays level and watches, then swap.
			const bool bFirst = t < 15.0f;
			const float u = t - (bFirst ? 5.0f : 15.0f);
			const bool bMine = nPlayer == (bFirst ? 1 : 2);
			SHORT nLook = 0;
			const char* psz;
			if (u < 0.4f)		{ nLook = 32767;  psz = bFirst ? "pose-p1-up-move" : "pose-p2-up-move"; }
			else if (u < 4.0f)	{ psz = bFirst ? "pose-p1-up" : "pose-p2-up"; }
			else if (u < 4.8f)	{ nLook = -32767; psz = bFirst ? "pose-p1-down-move" : "pose-p2-down-move"; }
			else if (u < 8.0f)	{ psz = bFirst ? "pose-p1-down" : "pose-p2-down"; }
			else if (u < 8.4f)	{ nLook = 32767;  psz = bFirst ? "pose-p1-level-move" : "pose-p2-level-move"; }
			else				{ psz = bFirst ? "pose-p1-level" : "pose-p2-level"; }
			if (bMine)
				raw.nRY = nLook;
			return psz;
		}
		t -= 10.0f;
		if (t < 18.0f) { raw.nButtons = kLThumb; raw.nLX = -32767; return "pose-lean-left"; }
		if (t < 19.5f) return "pose-centre";
		if (t < 22.5f) { raw.nButtons = kLThumb; raw.nLX = 32767; return "pose-lean-right"; }
		if (t < 22.65f) { raw.nLX = 32767; return "pose-click-released-first"; }
		if (t < 24.0f) return "pose-centre2";
		if (t < 26.5f) { raw.nButtons = kLeft; return "pose-dpad-left"; }
		if (t < 28.0f) return "pose-centre3";
		if (t < 28.2f) { raw.nButtons = kB; return "pose-crouch-press"; }
		if (t < 29.5f) return "pose-crouched";
		if (t < 29.9f) { raw.nRY = 32767; return "pose-crouch-up-move"; }
		if (t < 32.0f) return "pose-crouch-up";
		if (t < 32.4f) { raw.nRY = -32767; return "pose-crouch-level-move"; }
		if (t < 35.0f) { raw.nButtons = kLThumb; raw.nLX = -32767; return "pose-crouch-lean"; }
		if (t < 36.0f) return "pose-centre4";
		if (t < 36.2f) { raw.nButtons = kA; return "pose-stand-press"; }
		if (t < 38.0f) return "pose-stand";
		if (t < 45.0f) { raw.nLX = -32767; return "pose-to-wall"; }
		if (t < 46.0f) return "pose-at-wall";
		if (t < 49.0f) { raw.nButtons = kLThumb; raw.nLX = -32767; return "pose-wall-lean"; }
		return "pose-done";
	}

	// Test runs, +SplitBot 6: player 2 works through the weapon controls.
	inline const char* GunScript(float t, Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		if (t < 3.0f)  return "gun-idle";
		if (t < 3.15f) { raw.nRT = 255; return "gun-tap"; }
		if (t < 5.0f)  return "gun-after-tap";
		if (t < 6.0f)  { raw.nRT = 255; return "gun-burst"; }
		if (t < 8.0f)  return "gun-after-burst";
		if (t < 8.2f)  { raw.nButtons = kX; return "gun-reload-press"; }
		if (t < 12.0f) return "gun-reloading";
		if (t < 18.0f) { raw.nRT = 255; return "gun-empty-the-clip"; }
		if (t < 22.0f) return "gun-after-empty";
		if (t < 22.2f) { raw.nLT = 255; return "gun-aim-press"; }
		if (t < 23.5f) return "gun-aimed";
		if (t < 24.3f) { raw.nRT = 255; return "gun-aimed-fire"; }
		if (t < 25.5f) return "gun-aimed-after";
		if (t < 25.7f) { raw.nLT = 255; return "gun-unaim-press"; }
		if (t < 27.0f) return "gun-unaimed";
		if (t < 27.2f) { raw.nButtons = kY; return "gun-next-press"; }
		if (t < 30.5f) return "gun-switched";
		if (t < 31.5f) { raw.nRT = 255; return "gun-second-fire"; }
		if (t < 33.0f) return "gun-second-after";
		if (t < 34.5f) { raw.nRT = 255; raw.nLY = 32767; return "gun-run-fire"; }
		if (t < 36.0f) return "gun-stopped";
		return "gun-done";
	}

	// Test runs, +SplitBot 8: every gun in turn, 8 seconds each.
	inline const char* AllGunsScript(float t, Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		const float u = t - 8.0f * (int)(t / 8.0f);
		if (u < 2.0f)  return "all-ready";
		if (u < 3.5f)  { raw.nRT = 255; return "all-fire"; }
		if (u < 4.2f)  return "all-after";
		if (u < 4.4f)  { raw.nButtons = kX; return "all-reload"; }
		if (u < 7.2f)  return "all-reloading";
		if (u < 7.4f)  { raw.nButtons = kY; return "all-next"; }
		return "all-changing";
	}

	// Test runs, +SplitBot 9: both players pull the trigger for the same times.
	inline const char* RateScript(float t, Raw& raw)
	{
		memset(&raw, 0, sizeof(raw));
		if (t < 4.0f)  return "rate-wait";
		if (t < 6.0f)  { raw.nRT = 255; return "rate-two-seconds"; }
		if (t < 8.0f)  return "rate-gap";
		if (t < 8.15f) { raw.nRT = 255; return "rate-tap"; }
		if (t < 10.0f) return "rate-gap2";
		if (t < 20.0f) { raw.nRT = 255; return "rate-ten-seconds"; }
		return "rate-done";
	}

	struct LeanState
	{
		int nDir;
		bool bPlanted;
		DWORD nUntil;
	};

	// Hold the left stick's click and tilt it: lean, feet planted. D-pad left and right lean too.
	// Returns 1 left, -1 right, as CLeanMgr counts, and takes the movement out while planted.
	inline int Lean(State& pad, LeanState& lean)
	{
		const DWORD nNow = GetTickCount();
		if (pad.nButtons & kLThumb)
		{
			const float fOn = lean.nDir ? 0.25f : 0.4f;
			lean.nDir = pad.fMoveX < -fOn ? 1 : (pad.fMoveX > fOn ? -1 : 0);
			lean.bPlanted = true;
			lean.nUntil = nNow + 250;
		}
		else
		{
			lean.nDir = 0;
			// The click lets go before the stick centres: don't lurch out of cover meanwhile.
			if (lean.bPlanted && ((pad.fMoveX == 0.0f && pad.fMoveY == 0.0f) || (int)(nNow - lean.nUntil) >= 0))
				lean.bPlanted = false;
		}
		if (lean.bPlanted)
			pad.fMoveX = pad.fMoveY = 0.0f;
		if (lean.nDir)
			return lean.nDir;
		return (pad.nButtons & kLeft) ? 1 : ((pad.nButtons & kRight) ? -1 : 0);
	}

	inline void Convert(bool bConnected, const Raw& raw, WORD& nLastButtons, State& out)
	{
		memset(&out, 0, sizeof(out));
		out.bConnected = bConnected;
		if (bConnected)
		{
			out.nButtons = raw.nButtons;
			out.bFire = raw.nRT > 60;
			out.bAim = raw.nLT > 60;
			Stick(raw.nLX, raw.nLY, 7849.0f, out.fMoveX, out.fMoveY);
			Stick(raw.nRX, raw.nRY, 8689.0f, out.fLookX, out.fLookY);
		}
		out.nPressed = (WORD)(out.nButtons & ~nLastButtons);
		nLastButtons = out.nButtons;
	}
}
