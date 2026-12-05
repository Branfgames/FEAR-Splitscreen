// Player 2's flashlight, client half. Included once, by SplitSeatClient.inl.
//
// The stock first-person flashlight (Flashlight, record "Player_Narrow", as CPlayerMgr uses for player
// 1), following an invisible object at player 2's eye. Battery as CPlayerMgr::Update: drains while on
// (scaled by slow-mo the same way), recharges while off, goes out when empty; off and empty, D-pad up
// does nothing. Scripts that disable player 1's flashlight (FLASHLIGHT disable, signals) disable
// player 2's too.
#include "FlashLight.h"

Flashlight* g_pSplitQuietFlashlight = NULL;		// patch_flashlight.py: doesn't report to the server as player 1's
extern VarTrack g_vtFlashlightBattery;			// PlayerMgr.cpp, "FlashlightBattery"

namespace SplitFlash
{
	static Flashlight* s_pLight;
	static LTObjRef s_hFollow;
	static float s_fCharge, s_fMax, s_fRecharge;
	static bool s_bSentOn;
	static void (*s_pfnLog)(const char*, ...);

	static void SendState(bool bOn)
	{
		if (bOn == s_bSentOn)
			return;
		s_bSentOn = bOn;
		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(kSplitMsg_Flashlight);
		cMsg.Writebool(bOn);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	static void Destroy()
	{
		if (s_pLight)
		{
			s_pLight->TurnOff();
			debug_delete(s_pLight);
			s_pLight = NULL;
			g_pSplitQuietFlashlight = NULL;
		}
		if (s_hFollow)
			g_pLTClient->RemoveObject(s_hFollow);
		s_hFollow = NULL;
		s_bSentOn = false;		// the server's seat goes with the level
	}

	static bool Create()
	{
		if (s_pLight)
			return true;
		static bool s_bLogged = false;
		ObjectCreateStruct ocs;
		ocs.m_ObjectType = OT_NORMAL;
		s_hFollow = g_pLTClient->CreateObject(&ocs);
		if (!s_hFollow)
		{
			if (s_pfnLog && !s_bLogged)
				s_pfnLog("seat2 flashlight: no follow object\n");
			s_bLogged = true;
			return false;
		}
		s_pLight = debug_new(Flashlight);
		g_pSplitQuietFlashlight = s_pLight;
		if (!s_pLight->Initialize(s_hFollow, "Player_Narrow"))
		{
			if (s_pfnLog && !s_bLogged)
				s_pfnLog("seat2 flashlight: no Player_Narrow\n");
			s_bLogged = true;
			Destroy();
			return false;
		}
		s_pLight->Enable(true, 0.0f);
		s_fMax = s_pLight->GetMaxCharge();
		s_fRecharge = s_pLight->GetRechargeRate();
		s_fCharge = s_fMax;
		if (s_pfnLog)
			s_pfnLog("seat2 flashlight ready battery=%.1f recharge=%.2f\n", s_fMax, s_fRecharge);
		return true;
	}

	static bool BatteryOn()
	{
		return s_fMax > 0.0f && g_vtFlashlightBattery.GetFloat() > 0.0f;
	}

	// D-pad up, as player 1's COMMAND_ID_FLASHLIGHT.
	static void Toggle()
	{
		if (!Create())
			return;
		if (s_pLight->IsOn())
			s_pLight->TurnOff();
		else if (!(BatteryOn() && s_fCharge <= 0.0f))
			s_pLight->TurnOn();
		if (s_pfnLog)
			s_pfnLog("seat2 flashlight %s charge=%.1f/%.1f\n", s_pLight->IsOn() ? "on" : "off", s_fCharge, s_fMax);
	}

	// Every frame player 2 is in play. bAllowed false (down, riding): the light goes out.
	static void Update(const LTRigidTransform& tView, bool bAllowed, float dt)
	{
		if (!Create())
			return;
		Flashlight* pP1 = g_pPlayerMgr->GetFlashLight();
		const bool bEnabled = !pP1 || pP1->IsEnabled();
		if (bEnabled != s_pLight->IsEnabled())
			s_pLight->Enable(bEnabled, 0.0f);
		if (!bAllowed)
			s_pLight->TurnOff();

		g_pLTClient->SetObjectTransform(s_hFollow, tView);

		if (BatteryOn())
		{
			float fDilation = 1.0f;
			if (g_pPlayerMgr->IsInSlowMo())
			{
				uint32 nNum, nDenom;
				SimulationTimer::Instance().GetTimerTimeScale(nNum, nDenom);
				fDilation = (float)nNum / (float)nDenom;
			}
			const float fElapsed = fDilation * GameTimeTimer::Instance().GetTimerElapsedS();
			if (s_pLight->IsOn())
			{
				s_fCharge -= fElapsed;
				if (s_fCharge <= 0.0f)
				{
					s_pLight->TurnOff();
					if (s_pfnLog)
						s_pfnLog("seat2 flashlight battery empty\n");
				}
			}
			else
				s_fCharge += fElapsed * s_fRecharge;
			s_fCharge = LTCLAMP(s_fCharge, 0.0f, s_fMax);
		}
		s_pLight->Update(dt);
		SendState(s_pLight->IsOn());
	}

	static void HudFill(SplitStats& st)
	{
		st.pFlashlight = s_pLight;
		st.fFlashCharge = s_pLight ? s_fCharge : 0.0f;
		st.fFlashMax = s_pLight ? s_fMax : 0.0f;
	}
}
