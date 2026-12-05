// Native splitscreen: draw the world once per local player in one Start3D/End3D.
//
// Each seat is drawn into its own render target and then copied to its part of the screen.
// Drawing straight into a sub-rect works, except that the engine loses the sky in any viewport
// that doesn't start at the top of the screen (tested on Docks, whatever the draw order).
// Separate targets also give each seat its own previous-frame buffer for screen effects.
//
// The second view is player 2's eye (SplitSeatClient.inl). With no player 2 yet, for example in
// the first frames of a level, the game draws one full-screen view.
// Include in exactly one client .cpp, after the game headers.
#pragma once
#include <windows.h>
#include <stdio.h>
#include <math.h>
#include "SplitCrosshair.h"
#include "HUDMgr.h"

// PlayerCamera.cpp's own, defined further down that file: player 1's unzoomed field of view.
extern VarTrack g_vtFOVYNormal;
extern VarTrack g_vtFOVYWide;
extern VarTrack g_vtFOVAspectRatioScale;

namespace SplitView
{
	enum { kMaxSeats = 4 };
	enum Layout { kTopBottom = 0, kSideBySide = 1 };

	static VarTrack s_vtEnable;
	static VarTrack s_vtSeats;
	static VarTrack s_vtLayout;
	static VarTrack s_vtTestFlip;
	static bool s_bInit;
	static char s_szLog[MAX_PATH];

	struct Target
	{
		HRENDERTARGET h;
		uint32 w, h2;
	};
	static Target s_Targets[kMaxSeats];

	struct Stats
	{
		LARGE_INTEGER tStart;
		uint32 nFrames;
		double fViewMS[kMaxSeats];
	};
	static Stats s_Stats;
	static int s_nShownSeats;
	static Layout s_eShownLayout;
	static uint32 s_nScreenW, s_nScreenH;	// the real screen: the HUD's idea of it is one view while split

	// The HUD lays itself out for one view while there are two (SplitHUDScale.h). Only on a change.
	static void SetHUDView(bool bSplit, uint32 w, uint32 h)
	{
		if (g_SplitHUD.bActive == bSplit && (!bSplit || (g_SplitHUD.nWidth == w && g_SplitHUD.nHeight == h)))
			return;
		g_SplitHUD.bActive = bSplit;
		g_SplitHUD.nWidth = w;
		g_SplitHUD.nHeight = h;
		g_SplitHUD.vScale.Init((float)w / 640.0f, (float)h / 480.0f);
		if (g_pHUDMgr)
		{
			g_pHUDMgr->ScreenDimsChanged();
			g_pHUDMgr->UpdateLayout();
		}
		SplitSeats::HUDScaleChanged();
	}

	static void Init()
	{
		if (s_bInit) return;
		s_bInit = true;
		s_vtEnable.Init(g_pLTClient, "SplitScreen", NULL, 1.0f);
		s_vtSeats.Init(g_pLTClient, "SplitSeats", NULL, 2.0f);
		s_vtLayout.Init(g_pLTClient, "SplitLayout", NULL, 0.0f);
		s_vtTestFlip.Init(g_pLTClient, "SplitTestFlip", NULL, 0.0f);
		if (!SplitTestEnv("FEAR_SPLIT_LOG", s_szLog, MAX_PATH)) s_szLog[0] = 0;
		QueryPerformanceCounter(&s_Stats.tStart);
	}

	static int NumSeats()
	{
		Init();
		if (s_vtEnable.GetFloat() == 0.0f) return 1;
		return (s_vtSeats.GetFloat() >= 2.0f && SplitSeats::WantsView()) ? 2 : 1;
	}

	// Read every frame, so a change in Options > Display applies at once.
	static Layout CurrentLayout()
	{
		// Tests only: +SplitTestFlip 1 alternates every 7 seconds to exercise live switching.
		if (s_szLog[0] && s_vtTestFlip.GetFloat() != 0.0f)
			return (GetTickCount() / 7000) % 2 ? kSideBySide : kTopBottom;
		return s_vtLayout.GetFloat() == 1.0f ? kSideBySide : kTopBottom;
	}

	// Two seats follow the layout setting. Three or four are always a grid.
	static LTRect2f SeatRect(int nSeat, int nSeats, Layout eLayout)
	{
		if (nSeats <= 1) return LTRect2f(0.0f, 0.0f, 1.0f, 1.0f);
		if (nSeats == 2 && eLayout == kSideBySide)
			return LTRect2f(nSeat * 0.5f, 0.0f, (nSeat + 1) * 0.5f, 1.0f);
		if (nSeats == 2) return LTRect2f(0.0f, nSeat * 0.5f, 1.0f, (nSeat + 1) * 0.5f);
		float x = (nSeat % 2) * 0.5f, y = (nSeat / 2) * 0.5f;
		return LTRect2f(x, y, x + 0.5f, y + 0.5f);
	}

	// Half a screen has double or half the aspect. Share the change between the two axes:
	// keeping either one alone gives a fisheye or a letter slot.
	static LTVector2 SeatFOV(const LTVector2& vFull, int nSeats, Layout eLayout)
	{
		if (nSeats != 2) return vFull;
		const float k = eLayout == kSideBySide ? 1.0f / sqrtf(2.0f) : sqrtf(2.0f);
		return LTVector2(2.0f * atanf(tanf(vFull.x * 0.5f) * k),
						 2.0f * atanf(tanf(vFull.y * 0.5f) / k));
	}

	static HRENDERTARGET SeatTarget(int nSeat, uint32 w, uint32 h)
	{
		ILTRenderer* r = g_pLTClient->GetRenderer();
		Target& t = s_Targets[nSeat];
		if (t.h && (t.w != w || t.h2 != h))
		{
			r->ReleaseRenderTarget(t.h);
			t.h = NULL;
		}
		if (!t.h)
		{
			if (r->CreateRenderTarget(w, h, eRTO_DepthBuffer | eRTO_CurrentFrameEffect |
					eRTO_PreviousFrameEffect | eRTO_FogVolume, t.h) != LT_OK)
			{
				t.h = NULL;
			}
			t.w = w;
			t.h2 = h;
		}
		return t.h;
	}

	static double Ms(const LARGE_INTEGER& a, const LARGE_INTEGER& b)
	{
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart;
	}

	static void SetShown(HOBJECT hObj, bool bShow)
	{
		g_pCommonLT->SetObjectFlags(hObj, OFT_Flags, bShow ? FLAG_VISIBLE : 0, FLAG_VISIBLE);
	}

	// Attachments flagged "hide in first person" (gun, head gear), as HideShowAttachments does.
	// Returns how many models directly on the object it showed (the gun in hand is one).
	static int ShowAttachments(HOBJECT hObj, bool bShow, int nDepth)
	{
		HLOCALOBJ aList[20];
		uint32 nWritten = 0, nTotal = 0;
		int nModels = 0;
		g_pCommonLT->GetAttachments(hObj, aList, 20, nWritten, nTotal);
		for (uint32 i = 0; i < nWritten && i < 20; ++i)
		{
			uint32 nUser = 0, nType = 0;
			g_pCommonLT->GetObjectFlags(aList[i], OFT_User, nUser);
			if (nUser & USRFLG_ATTACH_HIDE1SHOW3)
			{
				SetShown(aList[i], bShow);
				g_pCommonLT->GetObjectType(aList[i], &nType);
				if (nType == OT_MODEL && nDepth == 0)
					++nModels;
			}
			if (nDepth < 3)
				ShowAttachments(aList[i], bShow, nDepth + 1);
		}
		return nModels;
	}

	// Player 1's first-person weapon models (both hands of the current, custom and grenade weapons),
	// hidden while player 2's view draws, then put back as they were.
	static HLOCALOBJ s_ahFPGun[6];
	static int s_nFPGuns;

	static void HideFirstPersonGuns()
	{
		s_nFPGuns = 0;
		CClientWeapon* apWpn[3] = { g_pClientWeaponMgr->GetCurrentClientWeapon(),
			g_pClientWeaponMgr->GetVisibleCustomWeapon(), CPlayerBodyMgr::Instance().GetGrenadeWeapon() };
		for (int w = 0; w < 3; ++w)
		{
			if (!apWpn[w])
				continue;
			HLOCALOBJ ah[2] = { apWpn[w]->GetRightHandModel(), apWpn[w]->GetLeftHandModel() };
			for (int h = 0; h < 2; ++h)
			{
				uint32 nFlags = 0;
				if (!ah[h] || g_pCommonLT->GetObjectFlags(ah[h], OFT_Flags, nFlags) != LT_OK || !(nFlags & FLAG_VISIBLE))
					continue;
				bool bDup = false;
				for (int k = 0; k < s_nFPGuns; ++k)
					bDup = bDup || s_ahFPGun[k] == ah[h];
				if (bDup || s_nFPGuns >= LTARRAYSIZE(s_ahFPGun))
					continue;
				SetShown(ah[h], false);
				s_ahFPGun[s_nFPGuns++] = ah[h];
			}
		}
	}

	static void RestoreFirstPersonGuns()
	{
		for (int k = 0; k < s_nFPGuns; ++k)
			SetShown(s_ahFPGun[k], true);
		s_nFPGuns = 0;
	}

	// Test log: player 1's right-hand socket against the gun hanging off them, as player 2's view draws.
	static void LogGunGap(HOBJECT hP1, const char* pszWhen)
	{
		static int s_n;
		static bool s_bThis;
		if (pszWhen[1] == 'r')		// "pre": one frame in 10, and its "post"
			s_bThis = (++s_n % 10) == 0;
		if (!s_szLog[0] || !s_bThis)
			return;
		static bool s_bListed;
		if (!s_bListed)		// once: the model's SMG upper-body animations, first- and third-person
		{
			s_bListed = true;
			if (FILE* f = fopen(s_szLog, "a"))
			{
				char sz[64];
				for (uint32 i = 0; i < 4000 && g_pModelLT->GetAnimName(hP1, i, sz, LTARRAYSIZE(sz)) == LT_OK; ++i)
					if (strstr(sz, "SMG"))
						fprintf(f, "p1anim %u %s\n", i, sz);
				fclose(f);
			}
		}
		HMODELSOCKET hSock;
		LTTransform tSock;
		const bool bSock = g_pModelLT->GetSocket(hP1, "RightHand", hSock) == LT_OK &&
			g_pModelLT->GetSocketTransform(hP1, hSock, tSock, true) == LT_OK;
		LTVector vObj;
		g_pLTClient->GetObjectPos(hP1, &vObj);
		HLOCALOBJ aList[20];
		uint32 nWritten = 0, nTotal = 0;
		g_pCommonLT->GetAttachments(hP1, aList, 20, nWritten, nTotal);
		{
			CClientWeapon* pWpn = g_pClientWeaponMgr->GetCurrentClientWeapon();
			uint32 nP1Vis = 0;
			g_pCommonLT->GetObjectFlags(hP1, OFT_Flags, nP1Vis);
			if (FILE* f = fopen(s_szLog, "a"))
			{
				fprintf(f, "p1view weapon=%s attachments=%u/%u socket=%d p1visible=%d fphidden=%d\n",
					pWpn && pWpn->GetWeaponRecord() ? g_pWeaponDB->GetRecordName(pWpn->GetWeaponRecord()) : "none",
					nWritten, nTotal, bSock ? 1 : 0, (nP1Vis & FLAG_VISIBLE) ? 1 : 0, s_nFPGuns);
				fclose(f);
			}
		}
		for (uint32 i = 0; i < nWritten && i < 20; ++i)
		{
			uint32 nType = 0, nVis = 0, nUser = 0, nFlags2 = 0;
			g_pCommonLT->GetObjectType(aList[i], &nType);
			g_pCommonLT->GetObjectFlags(aList[i], OFT_Flags, nVis);
			g_pCommonLT->GetObjectFlags(aList[i], OFT_User, nUser);
			g_pCommonLT->GetObjectFlags(aList[i], OFT_Flags2, nFlags2);
			float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
			g_pLTClient->GetObjectColor(aList[i], &r, &g, &b, &a);
			float fScale = 0.0f;
			g_pLTClient->GetObjectScale(aList[i], &fScale);
			HLOCALOBJ aSub[8];
			uint32 nSubW = 0, nSubT = 0;
			g_pCommonLT->GetAttachments(aList[i], aSub, 8, nSubW, nSubT);
			LTVector vAt;
			g_pLTClient->GetObjectPos(aList[i], &vAt);
			if (FILE* f = fopen(s_szLog, "a"))
			{
				fprintf(f, "p1att %u type=%u visible=%d hide1show3=%d flags=%08X flags2=%08X user=%08X alpha=%.2f scale=%.2f "
					"sub=%u dist=%.0f\n", i, nType, (nVis & FLAG_VISIBLE) ? 1 : 0, (nUser & USRFLG_ATTACH_HIDE1SHOW3) ? 1 : 0,
					nVis, nFlags2, nUser, a, fScale, nSubT, (vAt - vObj).Mag());
				fclose(f);
			}
			if (!bSock)
				continue;
			if (nType != OT_MODEL)
				continue;
			LTVector vGun;
			g_pLTClient->GetObjectPos(aList[i], &vGun);
			if (FILE* f = fopen(s_szLog, "a"))
			{
				fprintf(f, "p1gun %s fphidden=%d att%u gap=%.1f sock=%.1f,%.1f,%.1f gun=%.1f,%.1f,%.1f obj=%.1f,%.1f,%.1f\n", pszWhen,
					s_nFPGuns, i, (vGun - tSock.m_vPos).Mag(), tSock.m_vPos.x, tSock.m_vPos.y, tSock.m_vPos.z, vGun.x, vGun.y, vGun.z,
					vObj.x, vObj.y, vObj.z);
				fclose(f);
			}
		}
	}

	static void EndFrame(int nSeats, Layout eLayout, int nFailed)
	{
		if (!s_szLog[0]) return;
		++s_Stats.nFrames;
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		double fElapsed = Ms(s_Stats.tStart, now);
		if (fElapsed < 5000.0) return;
		if (FILE* f = fopen(s_szLog, "a"))
		{
			fprintf(f, "split seats=%d fps=%.1f failed=%d layout=%d", nSeats, s_Stats.nFrames * 1000.0 / fElapsed,
				nFailed, (int)eLayout);
			for (int i = 0; i < nSeats; ++i)
				fprintf(f, " view%d=%.2fms", i, s_Stats.fViewMS[i] / s_Stats.nFrames);
			fprintf(f, "\n");
			fclose(f);
		}
		memset(&s_Stats, 0, sizeof(s_Stats));
		s_Stats.tStart = now;
	}

	// Replaces the single RenderCamera call in CPlayerCamera::RenderCamera.
	static void Render(HLOCALOBJ hCamera)
	{
		ILTRenderer* r = g_pLTClient->GetRenderer();

		// Split only the main screen, never a render-target FX or pixel-doubling pass.
		const int nSeats = r->GetCurrentRenderTarget() ? 1 : NumSeats();
		if (!r->GetCurrentRenderTarget())
		{
			s_nShownSeats = nSeats;
			s_eShownLayout = CurrentLayout();
		}
		if (!r->GetCurrentRenderTarget())
			r->GetCurrentRenderTargetDims(s_nScreenW, s_nScreenH);
		if (nSeats == 1)
		{
			if (!r->GetCurrentRenderTarget())
				SetHUDView(false, 0, 0);
			LARGE_INTEGER a, b;
			QueryPerformanceCounter(&a);
			int nFailed = r->RenderCamera(hCamera) != LT_OK;
			QueryPerformanceCounter(&b);
			s_Stats.fViewMS[0] += Ms(a, b);
			EndFrame(1, kTopBottom, nFailed);
			return;
		}

		uint32 nScreenW, nScreenH;
		r->GetCurrentRenderTargetDims(nScreenW, nScreenH);
		const Layout eLayout = CurrentLayout();
		const bool bColumns = nSeats == 2 && eLayout == kSideBySide;
		const uint32 w = (nSeats > 2 || bColumns) ? nScreenW / 2 : nScreenW;
		const uint32 h = bColumns ? nScreenH : nScreenH / 2;
		SetHUDView(true, w, h);

		LTRect2f rOld;
		LTVector2 vOld;
		LTRigidTransform tEye;
		g_pLTClient->GetCameraRect(hCamera, rOld);
		g_pLTClient->GetCameraFOV(hCamera, &vOld.x, &vOld.y);
		g_pLTClient->GetObjectTransform(hCamera, &tEye);
		const LTVector2 vFOV = SeatFOV(vOld, nSeats, eLayout);
		const LTRect2f rFull(0.0f, 0.0f, 1.0f, 1.0f);

		// Player 2's own zoom: not the one player 1 happens to be aiming with.
		float fFovY2 = DEG2RAD(g_pInterfaceResMgr->IsWidescreen() ? g_vtFOVYWide.GetFloat() : g_vtFOVYNormal.GetFloat());
		fFovY2 /= SplitSeats::ViewZoom();
		const LTVector2 vBase2 = g_pInterfaceResMgr->GetScreenFOV(fFovY2, g_vtFOVAspectRatioScale.GetFloat());
		const LTVector2 vFOV2 = SeatFOV(vBase2, nSeats, eLayout);
		g_pLTClient->SetCameraRect(hCamera, rFull);
		g_pLTClient->SetCameraFOV(hCamera, vFOV.x, vFOV.y);

		int nFailed = 0;
		for (int i = 0; i < nSeats; ++i)
		{
			LARGE_INTEGER a, b;
			QueryPerformanceCounter(&a);

			HRENDERTARGET hTarget = SeatTarget(i, w, h);
			if (!hTarget || r->SetRenderTarget(hTarget) != LT_OK)
			{
				++nFailed;
				continue;
			}

			bool bHidSelf = false;
			bool bBodyWasShown = false;
			HOBJECT hShownP1 = NULL;
			if (i > 0)
			{
				LTRigidTransform tSeat;
				if (SplitSeats::GetView(tSeat))
					g_pLTClient->SetObjectTransform(hCamera, tSeat);

				// Player 1's first-person body is headless and drawn over walls. Player 2 sees
				// player 1's world model (the server object) instead, as anyone else would.
				HOBJECT hP1 = g_pLTClient->GetClientObject();
				if (hP1 && CPlayerBodyMgr::Instance().IsEnabled())
				{
					bBodyWasShown = !CPlayerBodyMgr::Instance().IsPlayerBodyHidden();
					if (bBodyWasShown)
						CPlayerBodyMgr::Instance().HidePlayerBody(true, false);
					// Player 1's first-person guns hang off that hidden body, posed for player 1's camera:
					// shown here they were a second gun trailing the world model's (owner: "almost as if
					// there's double"). The world model carries its own gun (ShowAttachments). Only when
					// it has one to show: in the owner's loaded save it didn't, and player 2 then saw no
					// gun at all; the first-person one (as before) beats none.
					SetShown(hP1, true);
					if (ShowAttachments(hP1, true, 0) > 0)
						HideFirstPersonGuns();
					else
						g_pClientWeaponMgr->SetWeaponDepthBiasTableIndex(eRenderLayer_None);
					LogGunGap(hP1, "pre");
					hShownP1 = hP1;
				}
				SplitSeats::ShowOwnModel(false);
				SplitSeats::ShowOwnBody(true);
				SplitSeats::ShowViewModel(true);
				g_pLTClient->SetCameraFOV(hCamera, vFOV2.x, vFOV2.y);
				bHidSelf = true;
			}

			r->ClearRenderTarget(CLEARRTARGET_ALL, 0);
			if (r->RenderCamera(hCamera) != LT_OK) ++nFailed;
			if (i == 1)
				SplitSeats::RenderHUD();	// player 2's HUD, into their view

			if (hShownP1)
			{
				SetShown(hShownP1, false);
				ShowAttachments(hShownP1, false, 0);
				RestoreFirstPersonGuns();
			}
			if (bBodyWasShown)
				CPlayerBodyMgr::Instance().HidePlayerBody(false, false);
			if (bHidSelf)
			{
				SplitSeats::ShowViewModel(false);
				SplitSeats::ShowOwnBody(false);
				SplitSeats::ShowOwnModel(true);
			}

			r->SetRenderTargetScreen();
			if (r->StretchRect(hTarget, rFull, NULL, SeatRect(i, nSeats, eLayout)) != LT_OK) ++nFailed;

			QueryPerformanceCounter(&b);
			s_Stats.fViewMS[i] += Ms(a, b);
		}

		g_pLTClient->SetObjectTransform(hCamera, tEye);
		g_pLTClient->SetCameraRect(hCamera, rOld);
		g_pLTClient->SetCameraFOV(hCamera, vOld.x, vOld.y);
		EndFrame(nSeats, eLayout, nFailed);
	}
}

bool SplitGetCrosshair(SplitCrosshair& out)
{
	using namespace SplitView;
	if (s_nShownSeats != 2 || !SplitSeats::WantsView())
		return false;
	const float w = (float)s_nScreenW, h = (float)s_nScreenH;
	const LTRect2f a = SeatRect(0, 2, s_eShownLayout), b = SeatRect(1, 2, s_eShownLayout);
	out.vPlayer1.Init(floorf((a.Left() + a.Right()) * 0.5f * w), floorf((a.Top() + a.Bottom()) * 0.5f * h));
	out.vPlayer2.Init(floorf((b.Left() + b.Right()) * 0.5f * w), floorf((b.Top() + b.Bottom()) * 0.5f * h));
	out.bShowPlayer2 = SplitSeats::GetCrosshair(out.fSpread2);
	return true;
}

// Down and revive: a red view and bleed-out bar while down, and the revive progress in both views.
void SplitDrawStatus()
{
	using namespace SplitView;
	SplitSeats::Status st;
	if (s_nShownSeats != 2 || !SplitSeats::GetStatus(st))
		return;
	const float w = (float)s_nScreenW, h = (float)s_nScreenH;
	const LTRect2f r1 = SeatRect(0, 2, s_eShownLayout), r2 = SeatRect(1, 2, s_eShownLayout);
	const float fScale = LTMAX(h / 1080.0f, 0.5f);
	g_pDrawPrim->SetTexture(NULL);
	g_pDrawPrim->SetRenderMode(eLTDrawPrimRenderMode_Modulate_Translucent);
	LTPoly_G4 q;
	struct Draw
	{
		LTPoly_G4& q;
		void operator()(float x, float y, float fw, float fh, uint32 argb) const
		{
			if (fw <= 0.0f || fh <= 0.0f)
				return;
			DrawPrimSetRGBA(q, argb);
			DrawPrimSetXYWH(q, floorf(x), floorf(y), floorf(fw), floorf(fh));
			g_pDrawPrim->DrawPrim(&q, 1);
		}
	} quad = { q };
	const float x2 = r2.Left() * w, y2 = r2.Top() * h, w2 = (r2.Right() - r2.Left()) * w, h2 = (r2.Bottom() - r2.Top()) * h;
	const float cx1 = (r1.Left() + r1.Right()) * 0.5f * w, cy1 = (r1.Top() + r1.Bottom()) * 0.5f * h;
	const float cx2 = x2 + w2 * 0.5f, cy2 = y2 + h2 * 0.5f;
	const uint32 kBack = 0x90000000, kRed = 0xE0D02828, kBlue = 0xE02A82D8, kGreen = 0xE030C040;

	if (st.bDowned)
		quad(x2, y2, w2, h2, 0x50A00000);

	// Health, armor, ammo and medkits are player 2's own stock HUD now (SplitHUD.inl).
	const float bh = 10.0f * fScale;
	(void)kBlue;

	if (st.bP1Downed)
	{
		// Player 1 down: their view red, the time left and player 2's revive under both crosshairs.
		const float x1 = r1.Left() * w, y1 = r1.Top() * h;
		quad(x1, y1, (r1.Right() - r1.Left()) * w, (r1.Bottom() - r1.Top()) * h, 0x50A00000);
		const float dw = 260.0f * fScale;
		quad(cx1 - dw * 0.5f - 2, cy1 + 100.0f * fScale - 2, dw + 4, bh + 4, kBack);
		quad(cx1 - dw * 0.5f, cy1 + 100.0f * fScale, dw * st.fP1Bleed, bh, kRed);
		quad(cx2 - dw * 0.5f - 2, cy2 + 100.0f * fScale - 2, dw + 4, bh + 4, kBack);
		quad(cx2 - dw * 0.5f, cy2 + 100.0f * fScale, dw * st.fP1Bleed, bh, kRed);
		if (st.fP1Revive > 0.0f)
		{
			quad(cx1 - dw * 0.5f, cy1 + 120.0f * fScale, dw * st.fP1Revive, bh, kGreen);
			quad(cx2 - dw * 0.5f, cy2 + 120.0f * fScale, dw * st.fP1Revive, bh, kGreen);
		}
	}

	if (st.bDowned)
	{
		// The time left before getting up beside player 1, under each crosshair.
		const float dw = 260.0f * fScale;
		quad(cx2 - dw * 0.5f - 2, cy2 + 60.0f * fScale - 2, dw + 4, bh + 4, kBack);
		quad(cx2 - dw * 0.5f, cy2 + 60.0f * fScale, dw * st.fBleed, bh, kRed);
		quad(cx1 - dw * 0.5f - 2, cy1 + 60.0f * fScale - 2, dw + 4, bh + 4, kBack);
		quad(cx1 - dw * 0.5f, cy1 + 60.0f * fScale, dw * st.fBleed, bh, kRed);
		if (st.fRevive > 0.0f)
		{
			quad(cx1 - dw * 0.5f, cy1 + 80.0f * fScale, dw * st.fRevive, bh, kGreen);
			quad(cx2 - dw * 0.5f, cy2 + 80.0f * fScale, dw * st.fRevive, bh, kGreen);
		}
	}
}
