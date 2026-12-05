// Client half of player 2. Included once, at the end of GameClientShell.cpp.
//
// Like player 1, player 2 has an invisible local body that the engine's player physics moves and
// the player animation trees animate. Position, view and animation go to the server each frame,
// and the server's model is what player 1 sees.
#include "SplitSeatClient.h"
#include "SplitShared.h"
#include "SplitPad.h"
#include "SplitMenu.h"
#include "AnimationContext.h"
#include "PlayerBodyMgr.h"
#include "ClientWeapon.h"
#include "iltinput.h"
#include "BindMgr.h"
#include "ProfileMgr.h"
#include "PickupItemFX.h"
#include "SplitPose.inl"
#include "SplitGun.inl"
#include "SplitHUD.inl"
#include "SplitFlash.inl"
#include "GameModeMgr.h"
#include "LadderFX.h"
#include "ClientDB.h"
#include "SFXMgr.h"

// LadderMgr.cpp's settings, for player 2's ladders (SplitLadder.inl).
extern VarTrack g_vtLadderBottomDist;
extern VarTrack g_vtLadderTopDist;
extern VarTrack g_vtLadderApproachAngle;
extern VarTrack g_vtLadderActivateDist;
bool g_bSplitSlowMoSeat = false;		// the slow-mo running is player 2's (patch_slowmo.py, CPlayerMgr)
static ILTInput* g_pLTInput;
define_holder(ILTInput, g_pLTInput);

namespace SplitSeats
{
	enum { kMain, kUpper, kLower, kCustom, kNumCtx };	// the order WriteAnimationInfo uses

	const float kYawSpeed = 3.4f;		// radians per second at full stick
	const float kPitchSpeed = 2.2f;
	const float kMaxPitch = 1.35f;
	const float kAirAccel = 0.3f;
	const float kFriction = 5.0f;		// DEFAULT_FRICTION in CMoveMgr.cpp
	const LTVector kStandDims(40.0f, 90.0f, 40.0f);		// until the first animation sets them

	struct Tuning
	{
		float fWalk, fRun, fJump, fCrawl, fAccel, fGravity;
	};

	struct Seat
	{
		LTObjRef hServer;
		LTObjRef hBody;
		ModelsDB::HMODEL hModel;
		CAnimationContext* apCtx[kNumCtx];
		uint32 nCtx;
		Tuning tune;
		bool bHaveCode, bOnGround, bJumped, bCrouched;
		uint8 nCode;
		float fYaw, fPitch;
		WORD nLastButtons;
		HMODELANIM hDimsAnim;
		LTVector vDims, vStandDims, vEye;
		float fAge;
		bool bRiding;		// player 1 is in a scripted ride or scene, player 2 comes along
		float fRideTime, fNoControlTime;
		bool bDuckLock;		// crouch-toggle option
		SplitPad::LeanState lean;
		float fBackHeld;
		// From the server: health and down state.
		float fHealth, fMaxHealth, fArmor, fMaxArmor, fBleedLeft;
		bool bDowned;
		uint8 nMedkits;
		float fRevive;		// how long player 1 has held Use beside player 2
		bool bP1Downed;
		float fP1BleedLeft, fP1Revive;	// player 1 down, and how long player 2 has held Use
		// From the server: player 2's own slow-mo meter, and whether the slow-mo running is theirs.
		float fSlowMo, fSlowMoMax, fSlowMoMin, fSlowMoRecharge;
		bool bSlowMoMine;
		// An animation that drives the camera (kicks): the view follows the Camera socket's rotation,
		// as CPlayerCamera does for player 1 (UpdateAnimCamera).
		bool bEyeSock, bAnimCam;
		LTRotation rEyeSock, rView, rCamSnap;
		double fCamBlendAt;
	};
	const float kReviveHold = 4.0f;		// owner's choice
	const float kReviveReach = 120.0f;
	const float kBleedOut = 30.0f;		// SplitDownServer.inl
	const float kRegroupHold = 0.6f;	// Back held this long regroups; shorter is the next grenade

	static Seat s_Seat;
	static float s_fHitDist;		// test runs: from the eye to what HitScript aims at
	static VarTrack s_vtEnable, s_vtSeats, s_vtPad, s_vtBot;
	static bool s_bInit;
	static DWORD s_nLastWant;
	static char s_szLog[MAX_PATH];

	static void Log(const char* fmt, ...)
	{
		if (!s_szLog[0])
			return;
		if (FILE* f = fopen(s_szLog, "a"))
		{
			va_list a;
			va_start(a, fmt);
			vfprintf(f, fmt, a);
			va_end(a);
			fclose(f);
		}
	}

	// Test runs: which devices FEAR's own input sees, and whether any pad is bound to a command.
	static void LogDevices()
	{
		uint32 nDevices = 0;
		if (!s_szLog[0] || !g_pLTInput || g_pLTInput->GetNumDevices(&nDevices) != LT_OK)
			return;
		for (uint32 i = 0; i < nDevices; ++i)
		{
			ILTInput::SDeviceDesc desc;
			if (g_pLTInput->GetDeviceDesc(i, &desc) != LT_OK)
				continue;
			int nBound = 0;
			for (uint32 j = 0; j < desc.m_nNumObjects; ++j)
			{
				CBindMgr::SBinding bind;
				if (CBindMgr::GetSingleton().GetDeviceBinding(i, j, 0, &bind))
					++nBound;
			}
			Log("engine device=%u category=%d objects=%u bound=%d name=%ls\n", i, (int)desc.m_eCategory,
				desc.m_nNumObjects, nBound, desc.m_sDisplayName);
		}
	}

	static void Init()
	{
		if (s_bInit)
			return;
		s_bInit = true;
		s_vtEnable.Init(g_pLTClient, "SplitScreen", NULL, 1.0f);
		s_vtSeats.Init(g_pLTClient, "SplitSeats", NULL, 2.0f);
		s_vtPad.Init(g_pLTClient, "SplitPad2", NULL, 1.0f);		// XInput slot of player 2
		s_vtBot.Init(g_pLTClient, "SplitBot", NULL, 0.0f);
		if (!SplitTestEnv("FEAR_SPLIT_LOG", s_szLog, MAX_PATH))
			s_szLog[0] = 0;
		SplitFlash::s_pfnLog = Log;
		SplitPad::Raw raw;
		for (int i = 0; i < 4; ++i)
			Log("pad slot=%d connected=%d\n", i, SplitPad::ReadDevice(i, raw) ? 1 : 0);
		LogDevices();
	}

	bool IsActive()
	{
		return s_Seat.hServer && s_Seat.hBody;
	}

	static void DestroyBody()
	{
		Seat& s = s_Seat;
		for (int i = 0; i < kNumCtx; ++i)
		{
			if (s.apCtx[i])
			{
				debug_delete(s.apCtx[i]);
				s.apCtx[i] = NULL;
			}
		}
		s.nCtx = 0;
		SplitGun::Destroy();
		SplitFlash::Destroy();
		SplitPose::BeforeRemove();
		if (s.hBody)
			g_pLTClient->RemoveObject(s.hBody);
		s.hBody = NULL;
		s.hModel = NULL;
		SplitPose::Destroy();
		memset(&s.lean, 0, sizeof(s.lean));
		s.hDimsAnim = INVALID_MODEL_ANIM;
		s.bHaveCode = s.bOnGround = s.bJumped = s.bCrouched = false;
		s.fAge = 0.0f;
		s.bRiding = s.bDuckLock = false;
		s.fRideTime = s.fNoControlTime = 0.0f;
		s.fBackHeld = 0.0f;
		s.fHealth = s.fMaxHealth = 100.0f;
		s.fArmor = s.fMaxArmor = s.fBleedLeft = s.fRevive = 0.0f;
		s.bDowned = false;
		s.nMedkits = 0;
		if (s.bP1Downed && g_pMoveMgr)
		{
			g_pMoveMgr->AllowMovement(true);	// player 2 left while player 1 was down
			if (g_pClientWeaponMgr)
				g_pClientWeaponMgr->EnableWeapons();
		}
		s.bP1Downed = false;
		s.fP1BleedLeft = s.fP1Revive = 0.0f;
		s.fSlowMo = s.fSlowMoMax = s.fSlowMoMin = s.fSlowMoRecharge = 0.0f;
		s.bSlowMoMine = false;
	}

	bool WantsView()
	{
		return IsActive() && !s_Seat.bRiding;
	}

	static int s_nWorldsLeft;		// tests: how many worlds this run has left (the exit check)

	void OnExitWorld()
	{
		++s_nWorldsLeft;
		DestroyBody();
		s_Seat.hServer = NULL;
		s_nLastWant = 0;
		g_bSplitSlowMoSeat = false;
	}

	static bool CreateBody(ModelsDB::HMODEL hModel)
	{
		Seat& s = s_Seat;
		const char* pszFile = g_pModelsDB->GetModelFilename(hModel);
		if (!pszFile || !pszFile[0])
			return false;

		ObjectCreateStruct ocs;
		ocs.m_ObjectType = OT_MODEL;
		ocs.SetFileName(pszFile);
		g_pModelsDB->CopyMaterialFilenames(hModel, ocs.m_Materials[0], LTARRAYSIZE(ocs.m_Materials),
			LTARRAYSIZE(ocs.m_Materials[0]));
		HOBJECT hBody = g_pLTClient->CreateObject(&ocs);
		if (!hBody)
			return false;
		s.hBody = hBody;
		s.hModel = hModel;

		ObjectContextTimer(s.hServer).ApplyTimerToObject(hBody);
		g_pLTClient->PhysicsSim()->SetObjectPhysicsGroup(hBody, PhysicsUtilities::ePhysicsGroup_UserPlayer);
		g_pCommonLT->SetObjectFlags(hBody, OFT_Flags, FLAG_SOLID | FLAG_GRAVITY, FLAG_GRAVITY | FLAG_VISIBLE | FLAG_SOLID);
		g_pCommonLT->SetObjectFlags(hBody, OFT_Client, CF_DONTSETDIMS, CF_DONTSETDIMS);
		const uint32 nFlags2 = FLAG2_PLAYERCOLLIDE | FLAG2_PLAYERSTAIRSTEP | FLAG2_SPECIALNONSOLID;
		g_pCommonLT->SetObjectFlags(hBody, OFT_Flags2, nFlags2, nFlags2);
		g_pPhysicsLT->SetFrictionCoefficient(hBody, kFriction);
		s.vDims = s.vStandDims = kStandDims;
		g_pPhysicsLT->SetObjectDims(hBody, &s.vDims, 0);
		SplitPose::Create(hBody, hModel);

		// The same trees and trackers CPlayerBodyMgr::InitAnimations sets up for player 1.
		const uint32 nTrees = g_pModelsDB->GetNumModelAnimationTrees(hModel);
		if (nTrees < 3)
			return false;
		s.nCtx = nTrees > 3 ? 4 : 3;
		const EnumAnimDesc aTrackers[kNumCtx] = { kAD_None, kAD_TRK_Upper, kAD_TRK_Lower, kAD_TRK_Custom };
		HMODELWEIGHTSET hNull = INVALID_MODEL_WEIGHTSET;
		g_pModelLT->FindWeightSet(hBody, g_pModelsDB->GetNullWeightSetName(), hNull);
		for (uint32 i = 0; i < s.nCtx; ++i)
		{
			s.apCtx[i] = debug_new(CAnimationContext);
			s.apCtx[i]->Init(hBody, hModel, aTrackers[i]);
			s.apCtx[i]->SetNullWeightset(hNull);

			const char* pszTree = g_pModelsDB->GetModelAnimationTree(hModel, 0);
			if (pszTree[0])
				s.apCtx[i]->AddAnimTreePacked(pszTree);
		}
		const int aOwnTree[kNumCtx] = { -1, 2, 1, 3 };		// tree 1 is lower, 2 upper, 3 custom
		for (uint32 i = 1; i < s.nCtx; ++i)
		{
			const char* pszTree = g_pModelsDB->GetModelAnimationTree(hModel, aOwnTree[i]);
			if (pszTree[0])
				s.apCtx[i]->AddAnimTreePacked(pszTree);
		}
		for (uint32 i = 0; i < s.nCtx; ++i)
			s.apCtx[i]->Disable();

		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(kSplitMsg_Trackers);
		cMsg.Writeuint8((uint8)s.nCtx);
		for (uint32 i = 0; i < s.nCtx; ++i)
		{
			const ANIMTRACKERID nId = s.apCtx[i]->GetTrackerID();
			cMsg.Writeuint8(nId);
			if (nId != MAIN_TRACKER)
			{
				HMODELWEIGHTSET hSet = INVALID_MODEL_WEIGHTSET;
				g_pModelLT->GetWeightSet(hBody, nId, hSet);
				cMsg.Writeuint32(hSet);
			}
		}
		cMsg.Writeuint8(s.apCtx[kLower]->GetTrackerID());
		SplitGun::Create(hBody, s.apCtx[kUpper], s.apCtx[kMain]);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
		return true;
	}

	// Player 2's numbers into their stock HUD items (SplitHUD.inl).
	static void UpdateHUD()
	{
		const Seat& s = s_Seat;
		SplitStats st;
		memset(&st, 0, sizeof(st));
		st.nHealth = (uint32)LTMAX(s.fHealth + 0.5f, 0.0f);
		st.nMaxHealth = (uint32)LTMAX(s.fMaxHealth + 0.5f, 1.0f);
		st.nArmor = (uint32)LTMAX(s.fArmor + 0.5f, 0.0f);
		st.nMaxArmor = (uint32)LTMAX(s.fMaxArmor + 0.5f, 0.0f);
		st.nMedkits = s.nMedkits;
		st.fSlowMoCur = s.fSlowMo;
		st.fSlowMoMin = s.fSlowMoMin;
		st.fSlowMoMax = s.fSlowMoMax;
		st.fSlowMoRecharge = s.fSlowMoRecharge;
		SplitFlash::HudFill(st);
		SplitGun::HudFill(st);
		SplitHUD::Update(st);
	}

	void RenderHUD()
	{
		if (IsActive() && s_Seat.bHaveCode && !s_Seat.bRiding)
			SplitHUD::Render();
	}

	void HUDScaleChanged()
	{
		SplitHUD::ScaleChanged();
	}

	static bool s_bTestP2Use;		// test runs: player 2 "holds" X

	// Player 1 down: no moving or shooting (CMoveMgr's own gate, which nothing else sets), but
	// looking around still works.
	static void SetP1Downed(bool bDowned)
	{
		if (g_pMoveMgr)
			g_pMoveMgr->AllowMovement(!bDowned);
		if (g_pClientWeaponMgr)
		{
			if (bDowned)
				g_pClientWeaponMgr->DisableWeapons();
			else
				g_pClientWeaponMgr->EnableWeapons();
		}
		s_Seat.fP1Revive = 0.0f;
		Log("player1 %s\n", bDowned ? "is down" : "is up");
	}

	// Player 2 holds X within reach of a downed player 1 for kReviveHold seconds.
	static bool UpdateReviveP1(float dtWall, bool bHolding)
	{
		Seat& s = s_Seat;
		bool bInReach = false;
		if (s.bP1Downed && s.hBody && g_pMoveMgr && g_pMoveMgr->GetObject())
		{
			LTVector vMe, vP1;
			g_pLTClient->GetObjectPos(s.hBody, &vMe);
			g_pLTClient->GetObjectPos(g_pMoveMgr->GetObject(), &vP1);
			bInReach = vMe.Dist(vP1) <= kReviveReach;
		}
		if (!bInReach || !bHolding)
		{
			if (s.fP1Revive > 0.0f)
				Log("player1 revive let go at %.1fs\n", s.fP1Revive);
			s.fP1Revive = 0.0f;
			return bInReach;		// X next to a downed partner never reloads
		}
		const float fWas = s.fP1Revive;
		s.fP1Revive += dtWall;
		if (fWas < kReviveHold && s.fP1Revive >= kReviveHold)
		{
			CAutoMessage cMsg;
			cMsg.Writeuint8(MID_SPLITSCREEN);
			cMsg.Writeuint8(kSplitMsg_ReviveP1);
			g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
			Log("player1 revive sent after %.1fs\n", s.fP1Revive);
		}
		return true;
	}

	void OnMessage(ILTMessage_Read* pMsg)
	{
		if (pMsg->Readuint8() != kSplitMsg_State)
			return;
		Init();

		Seat& s = s_Seat;
		HOBJECT hObj = pMsg->ReadObject();
		ModelsDB::HMODEL hModel = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pModelsDB->GetModelsCategory());
		const uint8 nCode = pMsg->Readuint8();
		const LTVector vPos = pMsg->ReadLTVector();
		const float fYaw = pMsg->Readfloat();
		s.tune.fWalk = pMsg->Readfloat();
		s.tune.fRun = pMsg->Readfloat();
		s.tune.fJump = pMsg->Readfloat();
		s.tune.fCrawl = pMsg->Readfloat();
		s.tune.fAccel = pMsg->Readfloat();
		s.tune.fGravity = pMsg->Readfloat();

		// The object reference resolves once the engine has created the object on this side.
		if (!hObj || !hModel)
			return;

		if (hObj != (HOBJECT)s.hServer || hModel != s.hModel || !s.hBody)
		{
			DestroyBody();
			s.hServer = hObj;
			if (!CreateBody(hModel))
			{
				Log("seat2 FAILED to create body\n");
				DestroyBody();
				return;
			}
			if (CUserProfile* p = g_pProfileMgr ? g_pProfileMgr->GetCurrentProfile() : NULL)
				Log("option crouchtoggle=%d\n", p->m_bCrouchToggle ? 1 : 0);
			Log("seat2 spawned model=%s trees=%u pos=(%.0f %.0f %.0f) run=%.0f walk=%.0f accel=%.0f gravity=%.0f\n",
				g_pModelsDB->GetModelFilename(hModel), s.nCtx, vPos.x, vPos.y, vPos.z,
				s.tune.fRun, s.tune.fWalk, s.tune.fAccel, s.tune.fGravity);
		}

		SplitGun::ReadState(pMsg);
		s.fHealth = pMsg->Readfloat();
		s.fMaxHealth = pMsg->Readfloat();
		s.fArmor = pMsg->Readfloat();
		s.fMaxArmor = pMsg->Readfloat();
		const bool bWasDowned = s.bDowned;
		s.bDowned = pMsg->Readbool();
		s.fBleedLeft = pMsg->Readfloat();
		s.nMedkits = pMsg->Readuint8();
		const bool bP1Was = s.bP1Downed;
		s.bP1Downed = pMsg->Readbool();
		s.fP1BleedLeft = pMsg->Readfloat();
		s.fSlowMo = pMsg->Readfloat();
		s.fSlowMoMax = pMsg->Readfloat();
		s.fSlowMoMin = pMsg->Readfloat();
		s.fSlowMoRecharge = pMsg->Readfloat();
		const bool bMineWas = s.bSlowMoMine;
		s.bSlowMoMine = pMsg->Readbool();
		if (s.bSlowMoMine != bMineWas)
			Log("seat2 slowmo %s charge=%.2f/%.2f\n", s.bSlowMoMine ? "running" : "over", s.fSlowMo, s.fSlowMoMax);
		if (s.bP1Downed != bP1Was)
			SetP1Downed(s.bP1Downed);
		if (s.bDowned != bWasDowned)
		{
			s.fRevive = 0.0f;
			if (s.bDowned)
				SplitGun::Stop();
			Log("seat2 %s hp=%.1f\n", s.bDowned ? "is down" : "is up", s.fHealth);
		}

		if (!s.bHaveCode || nCode != s.nCode)
		{
			s.bHaveCode = true;
			s.nCode = nCode;
			g_pLTClient->SetObjectPos(s.hBody, vPos);
			g_pPhysicsLT->SetVelocity(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
			s.fYaw = fYaw;
			s.fPitch = 0.0f;
			s.vEye = vPos + LTVector(0.0f, s.vDims.y * 0.75f, 0.0f);
			Log("seat2 teleport code=%d pos=(%.0f %.0f %.0f)\n", (int)nCode, vPos.x, vPos.y, vPos.z);
		}
	}

	static bool s_bTestP1Use;		// test runs: player 1 "holds" Use

	static bool PartnerInReach()
	{
		Seat& s = s_Seat;
		HOBJECT hP1 = g_pMoveMgr ? g_pMoveMgr->GetObject() : NULL;
		if (!s.hBody || !hP1 || !g_pPlayerMgr->IsPlayerAlive())
			return false;
		LTVector vMe, vP1;
		g_pLTClient->GetObjectPos(s.hBody, &vMe);
		g_pLTClient->GetObjectPos(hP1, &vP1);
		return vMe.Dist(vP1) <= kReviveReach;
	}

	// Player 1 holds Use beside player 2 for kReviveHold seconds. Letting go starts again.
	static void UpdateRevive(float dtWall)
	{
		Seat& s = s_Seat;
		const bool bHolding = s_bTestP1Use || CBindMgr::GetSingleton().IsCommandOn(COMMAND_ID_ACTIVATE);
		if (!s.bDowned || !bHolding || !PartnerInReach())
		{
			if (s.fRevive > 0.0f)
				Log("revive let go at %.1fs\n", s.fRevive);
			s.fRevive = 0.0f;
			return;
		}
		const float fWas = s.fRevive;
		s.fRevive += dtWall;
		if (fWas < kReviveHold && s.fRevive >= kReviveHold)
		{
			CAutoMessage cMsg;
			cMsg.Writeuint8(MID_SPLITSCREEN);
			cMsg.Writeuint8(kSplitMsg_Revive);
			g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
			Log("revive sent after %.1fs\n", s.fRevive);
		}
	}

	bool PartnerNeedsRevive()
	{
		return IsActive() && s_Seat.bDowned && PartnerInReach();
	}

	bool GetStatus(Status& st)
	{
		const Seat& s = s_Seat;
		if (!IsActive() || !s.bHaveCode)
			return false;
		st.fHealth = s.fMaxHealth > 0.0f ? LTCLAMP(s.fHealth / s.fMaxHealth, 0.0f, 1.0f) : 0.0f;
		st.fArmor = s.fMaxArmor > 0.0f ? LTCLAMP(s.fArmor / s.fMaxArmor, 0.0f, 1.0f) : 0.0f;
		st.nMedkits = s.nMedkits;
		st.bDowned = s.bDowned;
		st.fBleed = LTCLAMP(s.fBleedLeft / kBleedOut, 0.0f, 1.0f);
		st.fRevive = LTCLAMP(s.fRevive / kReviveHold, 0.0f, 1.0f);
		st.bP1Downed = s.bP1Downed;
		st.fP1Bleed = LTCLAMP(s.fP1BleedLeft / kBleedOut, 0.0f, 1.0f);
		st.fP1Revive = LTCLAMP(s.fP1Revive / kReviveHold, 0.0f, 1.0f);
		return true;
	}

	static void SendTestHurt(float fAmount, bool bPlayer1 = false)
	{
		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(kSplitMsg_TestHurt);
		cMsg.Writefloat(fAmount);
		cMsg.Writeuint8(bPlayer1 ? 1 : 0);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	// Test runs, +SplitBot 12: hurt, down, a revive let go early, a full revive, then a bleed-out.
	static const char* DownScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		s_bTestP1Use = false;
		static int s_nStep = 0;
		const float t = s.fAge;
		struct Hurt { float t, fAmount; };
		const Hurt aHurt[] = { { 5.0f, 30.0f }, { 9.0f, 1000.0f }, { 23.0f, 1000.0f } };
		if (s_nStep < (int)LTARRAYSIZE(aHurt) && t >= aHurt[s_nStep].t)
		{
			Log("test hurt %.0f at %.1fs\n", aHurt[s_nStep].fAmount, t);
			SendTestHurt(aHurt[s_nStep].fAmount);
			++s_nStep;
		}
		if (t < 3.0f)
			return "down-wait";
		if (t < 3.9f) { raw.nButtons = SplitPad::kBack; return "down-regroup"; }
		if (t < 9.0f)
			return "down-hurt";
		if (t < 11.0f)
		{
			raw.nLY = 32767;			// down: these must do nothing
			raw.nRT = 255;
			raw.nButtons = SplitPad::kA;
			return "down-try-moving";
		}
		if (t < 12.0f)
			return "down-wait2";
		if (t < 14.0f) { s_bTestP1Use = true; return "down-revive-short"; }
		if (t < 15.0f)
			return "down-let-go";
		if (t < 20.0f) { s_bTestP1Use = true; return "down-revive"; }
		if (t < 23.0f)
		{
			raw.nLY = 20000;			// up again: walks
			return "down-walk-again";
		}
		return t < 56.0f ? "down-bleeding" : "down-done";
	}

	// Test runs, +SplitBot 13: player 1 down, a revive let go early, a full revive by player 2, a
	// bleed-out, then both down (player 1 dies the stock way).
	static const char* DownP1Script(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		s_bTestP2Use = false;
		static int s_nStep = 0;
		const float t = s.fAge;
		struct Hurt { float t, fAmount; bool bP1; };
		const Hurt aHurt[] = { { 5.0f, 1000.0f, true }, { 18.0f, 1000.0f, true }, { 52.0f, 1000.0f, false },
			{ 54.0f, 1000.0f, true } };
		if (s_nStep < (int)LTARRAYSIZE(aHurt) && t >= aHurt[s_nStep].t)
		{
			Log("test hurt %s %.0f at %.1fs\n", aHurt[s_nStep].bP1 ? "player1" : "player2", aHurt[s_nStep].fAmount, t);
			SendTestHurt(aHurt[s_nStep].fAmount, aHurt[s_nStep].bP1);
			++s_nStep;
		}
		if (t < 3.0f)
			return "p1down-wait";
		if (t < 3.9f) { raw.nButtons = SplitPad::kBack; return "p1down-regroup"; }
		if (t < 7.0f)
			return "p1down-hurt";
		if (t < 9.0f) { s_bTestP2Use = true; return "p1down-revive-short"; }
		if (t < 10.0f)
			return "p1down-let-go";
		if (t < 15.0f) { s_bTestP2Use = true; return "p1down-revive"; }
		if (t < 18.0f)
			return "p1down-up";
		if (t < 50.0f)
			return "p1down-bleeding";
		return t < 54.0f ? "p1down-p2-down" : "p1down-both-down";
	}

	// Test runs, +SplitBot 15: player 2's slow-mo on and off, player 1's slow-mo (which player 2's RB
	// must not end), then player 2's slow-mo ended by going down. Real seconds: slow-mo slows fAge.
	static const char* SlowMoScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0;
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		const bool bFull = s.fSlowMoMax > 0.0f && s.fSlowMo >= s.fSlowMoMax * 0.95f;
		switch (s_nStep)
		{
		case 0:		// wait for a full meter (or give up waiting at 60 s)
			if (s.fAge < 3.0f || (!bFull && t < 60.0))		// fAge waits for the intro ride
				return "slowmo-wait-full";
			raw.nButtons = SplitPad::kRB;
			Log("test p2 slowmo on at %.1fs\n", t);
			break;
		case 1:
			if (dt < 3.0)
				return "slowmo-p2-running";
			raw.nButtons = SplitPad::kRB;
			Log("test p2 slowmo off at %.1fs\n", t);
			break;
		case 2:
			if (dt < 2.0)
				return "slowmo-p2-after";
			Log("test p1 slowmo on at %.1fs p1charge=%.2f\n", t, (float)g_pPlayerMgr->GetSlowMoCurCharge());
			g_pPlayerMgr->OnCommandOn(COMMAND_ID_SLOWMO);	// what player 1's RB does
			break;
		case 3:
			if (dt < 1.5)
				return "slowmo-p1-running";
			raw.nButtons = SplitPad::kRB;	// not theirs: must not end it
			Log("test p2 presses RB in player 1's slowmo at %.1fs\n", t);
			break;
		case 4:
			if (dt < 1.5)
				return "slowmo-p1-still";
			Log("test p1 slowmo off at %.1fs in=%d\n", t, g_pPlayerMgr->IsInSlowMo() ? 1 : 0);
			g_pPlayerMgr->OnCommandOn(COMMAND_ID_SLOWMO);
			break;
		case 5:
			if (dt < 2.0 || s.fSlowMo < s.fSlowMoMin + 1.0f)
				return "slowmo-recharge";
			raw.nButtons = SplitPad::kRB;
			Log("test p2 slowmo on again at %.1fs\n", t);
			break;
		case 6:
			if (dt < 1.0)
				return "slowmo-p2-again";
			Log("test hurt player2 1000 at %.1fs\n", t);
			SendTestHurt(1000.0f);
			break;
		default:
			return dt < 4.0 ? "slowmo-p2-down" : "slowmo-done";
		}
		++s_nStep;
		s_fStepAt = t;
		return "slowmo-step";
	}

#include "SplitLadder.inl"

	// Test runs, +SplitBot 22: a ladder of the level (FEAR_SPLIT_LADDER = its index, default the first
	// one at least 150 high). Player 2 is put at its foot, X, climbs over the top, then X from above and
	// down again. Real seconds.
	static const char* LadderScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0, s_fLog = 0.0;
		static float s_fStartY = 0.0f;
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		LTVector vPos;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		if (t >= s_fLog && s_nStep >= 1)
		{
			s_fLog = t + 0.5;
			Log("ladder t=%.1f step=%d pos=%.0f,%.0f,%.0f climbing=%d ground=%d\n", t, s_nStep, vPos.x, vPos.y, vPos.z,
				SplitLadder::IsClimbing() ? 1 : 0, s.bOnGround ? 1 : 0);
		}
		switch (s_nStep)
		{
		case 0:
		{
			if (s.fAge < 3.0f)
				return "ladder-wait";
			SplitLadder::LogAll();
			CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_LADDER_ID);
			char sz[16];
			int nWant = SplitTestEnv("FEAR_SPLIT_LADDER", sz, LTARRAYSIZE(sz)) ? atoi(sz) : -1;
			CLadderFX* pLadder = NULL;
			for (int i = 0; pList && i < pList->GetSize() && !pLadder; ++i)
			{
				CLadderFX* p = (CLadderFX*)(*pList)[i];
				if (p && (nWant >= 0 ? i == nWant : p->GetTop().y - p->GetBottom().y >= 150.0f))
				{
					pLadder = p;
					Log("test ladder %d\n", i);
				}
			}
			if (!pLadder)
			{
				Log("test: no ladder\n");
				s_nStep = 99;
				return "ladder-none";
			}
			const LTVector vFwd = pLadder->GetRotation().Forward();
			LTVector vAt = pLadder->GetBottom() + vFwd * (g_vtLadderBottomDist.GetFloat() + 16.0f);
			vAt.y = pLadder->GetBottom().y + s.vDims.y + 8.0f;
			g_pLTClient->SetObjectPos(s.hBody, vAt);
			g_pPhysicsLT->SetVelocity(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
			s.fYaw = SplitLadder::FacingYaw(pLadder);
			s_fStartY = vAt.y;
			Log("test put at the foot %.0f,%.0f,%.0f\n", vAt.x, vAt.y, vAt.z);
			{
				// Player 1 a few steps behind and to the side, facing the ladder: their view shows the climb.
				const LTVector vRight = pLadder->GetRotation().Right();
				LTVector vP1 = pLadder->GetBottom() + vFwd * 260.0f + vRight * 60.0f;
				vP1.y = vAt.y;
				LTVector vLook = pLadder->GetBottom() - vP1;
				const float fYaw1 = atan2f(vLook.x, vLook.z);
				CAutoMessage cMsg;
				cMsg.Writeuint8(MID_SPLITSCREEN);
				cMsg.Writeuint8(kSplitMsg_TestP1At);
				cMsg.WriteLTVector(vP1);
				cMsg.Writefloat(fYaw1);
				g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
			}
			break;
		}
		case 1:
			if (dt < 1.5)
				return "ladder-settle";
			raw.nButtons = SplitPad::kX;
			Log("test X at the foot, ground=%d\n", s.bOnGround ? 1 : 0);
			break;
		case 2:
			if (dt < 0.5)
				return "ladder-mounting";
			if (SplitLadder::IsClimbing() && dt < 30.0)
			{
				raw.nLY = 32767;
				return "ladder-up";
			}
			Log("test up done after %.1fs: climbed %.0f, climbing=%d\n", dt, vPos.y - s_fStartY, SplitLadder::IsClimbing() ? 1 : 0);
			break;
		case 3:
			if (dt < 1.0)
				return "ladder-top-settle";
			if (dt < 1.5)
			{
				raw.nButtons = SplitPad::kX;		// back to the ladder: X must do nothing
				return "ladder-top-x-facing-away";
			}
			if (dt < 2.0)
				return SplitLadder::IsClimbing() ? "ladder-top-WRONGLY-ON" : "ladder-top-turn";
			s.fYaw += MATH_PI;		// turn round to the ladder (test shortcut for the stick)
			Log("test X at the top, facing the ladder, ground=%d\n", s.bOnGround ? 1 : 0);
			raw.nButtons = SplitPad::kX;
			break;
		case 4:
			if (dt < 0.5)
				return "ladder-mounting-top";
			if (SplitLadder::IsClimbing() && dt < 30.0)
			{
				raw.nLY = -32767;
				return "ladder-down";
			}
			Log("test down done after %.1fs: now %.0f from the start height, climbing=%d\n", dt, vPos.y - s_fStartY,
				SplitLadder::IsClimbing() ? 1 : 0);
			break;
		default:
			return dt < 4.0 ? "ladder-after" : "ladder-done";
		}
		++s_nStep;
		s_fStepAt = t;
		return "ladder-step";
	}

	// Test runs, +SplitBot 23: every ladder of the level in turn, as LadderScript does one. One line per
	// ladder: "ladder-result <i> <verdict> ..." where the verdict is ok or what went wrong first.
	static const char* AllLaddersScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0, s_nLadder = 0, s_nDone = 0, s_nOk = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0;
		static float s_fFootY = 0.0f, s_fTopY = 0.0f;
		static char s_szNote[160];
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		if (s.fAge < 3.0f)
			return "ladders-wait";
		CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_LADDER_ID);
		const int nCount = pList ? pList->GetSize() : 0;
		CLadderFX* pLadder = s_nLadder < nCount ? (CLadderFX*)(*pList)[s_nLadder] : NULL;
		LTVector vPos;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		struct Local
		{
			static void Result(int i, const char* pszVerdict, CLadderFX* p, int& nDone, int& nOk, char* szNote)
			{
				Log("ladder-result %d %s height=%.0f at=%.0f,%.0f,%.0f %s\n", i, pszVerdict,
					p ? p->GetTop().y - p->GetBottom().y : 0.0f, p ? p->GetBottom().x : 0.0f, p ? p->GetBottom().y : 0.0f,
					p ? p->GetBottom().z : 0.0f, szNote);
				++nDone;
				if (!strcmp(pszVerdict, "ok"))
					++nOk;
				szNote[0] = 0;
			}
		};
		if (s_nStep == 0)
		{
			// Next ladder (empty slots skipped), or the end.
			while (s_nLadder < nCount && !(*pList)[s_nLadder])
				++s_nLadder;
			if (s_nLadder >= nCount)
			{
				if (s_nStep != 99)
					Log("ladders done: %d of %d ok\n", s_nOk, s_nDone);
				s_nStep = 99;
				return "ladders-done";
			}
		}
		if (s_nStep == 99)
			return "ladders-done";
		if (!pLadder)
		{
			s_nStep = 0;
			++s_nLadder;
			return "ladders-gone";
		}
		bool bNext = false;
		switch (s_nStep)
		{
		case 0:
		{
			if (SplitLadder::IsClimbing())
				SplitLadder::Release("test reset");
			const LTVector vFwd = pLadder->GetRotation().Forward();
			LTVector vAt = pLadder->GetBottom() + vFwd * (g_vtLadderBottomDist.GetFloat() + 16.0f);
			vAt.y = pLadder->GetBottom().y + s.vDims.y + 8.0f;
			g_pLTClient->SetObjectPos(s.hBody, vAt);
			g_pPhysicsLT->SetVelocity(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
			s.fYaw = SplitLadder::FacingYaw(pLadder);
			s_szNote[0] = 0;
			break;
		}
		case 1:
			if (dt < 1.2)
				return "ladders-settle";
			s_fFootY = vPos.y;
			raw.nButtons = SplitPad::kX;
			break;
		case 2:
			if (dt < 0.4)
				return "ladders-mounting";
			if (!SplitLadder::IsClimbing())
			{
				LTSNPrintF(s_szNote, LTARRAYSIZE(s_szNote), "ground=%d foot=%.0f", s.bOnGround ? 1 : 0, vPos.y);
				Local::Result(s_nLadder, "no-mount-below", pLadder, s_nDone, s_nOk, s_szNote);
				bNext = true;
			}
			break;
		case 3:
			if (SplitLadder::IsClimbing() && dt < 20.0)
			{
				raw.nLY = 32767;
				return "ladders-up";
			}
			if (SplitLadder::IsClimbing())
			{
				LTSNPrintF(s_szNote, LTARRAYSIZE(s_szNote), "stuck at %.0f of %.0f", vPos.y, pLadder->GetTop().y);
				SplitLadder::Release("test stuck");
				Local::Result(s_nLadder, "stuck-going-up", pLadder, s_nDone, s_nOk, s_szNote);
				bNext = true;
			}
			else if (strcmp(SplitLadder::s_pszLastOff, "top"))
			{
				LTSNPrintF(s_szNote, LTARRAYSIZE(s_szNote), "off by %s at %.0f", SplitLadder::s_pszLastOff, vPos.y);
				Local::Result(s_nLadder, "off-before-top", pLadder, s_nDone, s_nOk, s_szNote);
				bNext = true;
			}
			break;
		case 4:
			if (dt < 1.5)
				return "ladders-top-land";
			s_fTopY = vPos.y;
			// Landed on the floor up there: well above the foot, and standing.
			if (!s.bOnGround || s_fTopY < s_fFootY + (pLadder->GetTop().y - pLadder->GetBottom().y) * 0.5f)
			{
				LTSNPrintF(s_szNote, LTARRAYSIZE(s_szNote), "after the top: y=%.0f foot=%.0f ground=%d", s_fTopY, s_fFootY,
					s.bOnGround ? 1 : 0);
				Local::Result(s_nLadder, "bad-top-landing", pLadder, s_nDone, s_nOk, s_szNote);
				bNext = true;
				break;
			}
			s.fYaw += MATH_PI;			// turn round to the ladder
			raw.nButtons = SplitPad::kX;
			break;
		case 5:
			if (dt < 0.4)
				return "ladders-mounting-top";
			if (!SplitLadder::IsClimbing() && dt < 3.0)
			{
				// Not in reach: walk back towards the ladder, as a player would, trying X as it goes.
				LTVector vTo = pLadder->GetBottom() - vPos;
				vTo.y = 0.0f;
				s.fYaw = atan2f(vTo.x, vTo.z);
				raw.nLY = 9000;
				if (fmod(dt, 0.3) < 0.1)
					raw.nButtons = SplitPad::kX;
				return "ladders-approach-top";
			}
			if (!SplitLadder::IsClimbing())
			{
				LTSNPrintF(s_szNote, LTARRAYSIZE(s_szNote), "top y=%.0f", vPos.y);
				Local::Result(s_nLadder, "no-mount-above", pLadder, s_nDone, s_nOk, s_szNote);
				bNext = true;
			}
			break;
		case 6:
			if (SplitLadder::IsClimbing() && dt < 20.0)
			{
				raw.nLY = -32767;
				return "ladders-down";
			}
			if (SplitLadder::IsClimbing())
			{
				SplitLadder::Release("test stuck");
				LTSNPrintF(s_szNote, LTARRAYSIZE(s_szNote), "stuck at %.0f", vPos.y);
				Local::Result(s_nLadder, "stuck-going-down", pLadder, s_nDone, s_nOk, s_szNote);
				bNext = true;
			}
			break;
		case 7:
			if (dt < 1.0)
				return "ladders-bottom-land";
			// Back where it started, or a short drop below (a ladder that ends above the floor).
			if (vPos.y > s_fFootY + 40.0f || vPos.y < s_fFootY - 130.0f || !s.bOnGround)
			{
				LTSNPrintF(s_szNote, LTARRAYSIZE(s_szNote), "down at y=%.0f foot=%.0f ground=%d off=%s", vPos.y, s_fFootY,
					s.bOnGround ? 1 : 0, SplitLadder::s_pszLastOff);
				Local::Result(s_nLadder, "bad-bottom", pLadder, s_nDone, s_nOk, s_szNote);
			}
			else
			{
				LTSNPrintF(s_szNote, LTARRAYSIZE(s_szNote), "top floor %.0f above the foot", s_fTopY - s_fFootY);
				Local::Result(s_nLadder, "ok", pLadder, s_nDone, s_nOk, s_szNote);
			}
			bNext = true;
			break;
		}
		if (bNext)
		{
			s_nStep = 0;
			++s_nLadder;
		}
		else
			++s_nStep;
		s_fStepAt = t;
		return "ladders-step";
	}

	// Test runs, +SplitBot 24 (milestone 5): the level's own exit with player 2 far from player 1. Player 2
	// is hurt a little (to see the state carried), walks off, then FEAR_SPLIT_EXIT ("Object|MESSAGE")
	// fires; no level change in 20 s: "Player|ExitLevel" as a fallback. On the next level: where player
	// 2 is and their health. Real seconds.
	static void SendTrigger(const char* pszObject, const char* pszMsg);		// defined with DreamScript
	static void SendTriggers(const char* pszVar, const char* pszDefault);

	static const char* ExitScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0, s_nWorldsAt = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0;
		static float s_fHpBefore = 0.0f, s_fArmorBefore = 0.0f;
		s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		HOBJECT hP1 = g_pMoveMgr ? g_pMoveMgr->GetObject() : NULL;
		float fApart = -1.0f;
		if (s.hBody && hP1)
		{
			LTVector vMe, vP1;
			g_pLTClient->GetObjectPos(s.hBody, &vMe);
			g_pLTClient->GetObjectPos(hP1, &vP1);
			fApart = vMe.Dist(vP1);
		}
		switch (s_nStep)
		{
		case 0:
			if (s.fAge < 3.0f)
				return "exit-wait";
			Log("test hurt player2 23 at %.1fs\n", t);
			SendTestHurt(23.0f);
			break;
		case 1:
			if (dt < 4.0)
			{
				raw.nLY = 32767;		// away from player 1
				return "exit-walk-away";
			}
			s_fHpBefore = s.fHealth;
			s_fArmorBefore = s.fArmor;
			s_nWorldsAt = s_nWorldsLeft;
			Log("test exit at %.1fs: player 2 %.0f units from player 1, hp=%.0f armor=%.0f\n", t, fApart, s.fHealth, s.fArmor);
			SendTriggers("FEAR_SPLIT_EXIT", "Player|ExitLevel");
			break;
		case 2:
			if (s_nWorldsLeft != s_nWorldsAt)
				break;
			if (dt >= 20.0)
			{
				Log("test no level change 20 s after the exit object: fallback\n");
				SendTrigger("Player", "ExitLevel");
				break;
			}
			return "exit-waiting";
		case 3:
			if (s_nWorldsLeft == s_nWorldsAt && dt < 40.0)
				return "exit-waiting-fallback";
			if (s_nWorldsLeft == s_nWorldsAt)
			{
				Log("test exit FAILED: no level change\n");
				s_nStep = 99;
				return "exit-failed";
			}
			break;
		case 4:
			// The next level: player 2 back in play (rides wait), then a second to settle.
			if (!IsActive() || s.fAge < 1.0f)
				return "exit-new-level";
			Log("test next level: player 2 %.0f units from player 1, hp=%.0f armor=%.0f (before %.0f/%.0f)\n", fApart,
				s.fHealth, s.fArmor, s_fHpBefore, s_fArmorBefore);
			break;
		default:
			return "exit-done";
		}
		// A level change straight from step 2 skips the fallback's wait.
		if (s_nStep == 2 && s_nWorldsLeft != s_nWorldsAt)
			s_nStep = 4;
		else
			++s_nStep;
		s_fStepAt = t;
		return "exit-step";
	}

	// Test runs, +SplitBot 19 (milestone 5): change player 2 (hurt, fire, slow-mo), quicksave, hurt again,
	// quickload (the second hurt must be undone), then the next level. Compare the log's "save:" and
	// "seat2 restored:" lines. Real seconds.
	static const char* SaveScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0;
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		switch (s_nStep)
		{
		case 0:
			if (s.fAge < 3.0f)
				return "save-wait";
			Log("test hurt player2 37 at %.1fs\n", t);
			SendTestHurt(37.0f);
			break;
		case 1:
			if (dt < 1.0)
				return "save-hurt";
			break;
		case 2:
			if (dt < 1.0) { raw.nRT = 255; return "save-fire"; }
			raw.nButtons = SplitPad::kRB;
			Log("test p2 slowmo on at %.1fs\n", t);
			break;
		case 3:
			if (dt < 2.0)
				return "save-slowmo";
			raw.nButtons = SplitPad::kRB;
			Log("test p2 slowmo off at %.1fs\n", t);
			break;
		case 4:
			if (dt < 2.0)
				return "save-before";
			Log("test quicksave at %.1fs hp=%.0f armor=%.0f slowmo=%.2f\n", t, s.fHealth, s.fArmor, s.fSlowMo);
			((IClientShell*)g_pGameClientShell)->OnKeyUp(VK_F5);
			break;
		case 5:
			if (dt < 6.0)
				return "save-saved";
			Log("test hurt player2 30 after the save at %.1fs\n", t);
			SendTestHurt(30.0f);
			break;
		case 6:
			if (dt < 2.0)
				return "save-hurt-again";
			Log("test quickload at %.1fs hp=%.0f\n", t, s.fHealth);
			if (!g_pMissionMgr->StartGameFromContinue())
				Log("test quickload FAILED\n");
			break;
		case 7:
			if (dt < 8.0)
				return "save-loaded";
			Log("test after load hp=%.0f armor=%.0f slowmo=%.2f; next level at %.1fs\n", s.fHealth, s.fArmor, s.fSlowMo, t);
			{
				CAutoMessage cMsg;
				cMsg.Writeuint8(MID_CONSOLE_TRIGGER);
				cMsg.WriteString("Player");
				cMsg.WriteString("ExitLevel");
				g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
			}
			break;
		case 8:
			if (dt < 10.0)
				return "save-next-level";
			Log("test on the next level hp=%.0f armor=%.0f slowmo=%.2f\n", s.fHealth, s.fArmor, s.fSlowMo);
			break;
		default:
			return "save-done";
		}
		++s_nStep;
		s_fStepAt = t;
		return "save-step";
	}

	// Test runs, +SplitBot 20 (Docks): a level-style TELEPORT message moves player 1 about 1200 units up
	// the yard; player 2 must end up beside them. Real seconds.
	static const char* TeleportScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0;
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		HOBJECT hP1 = g_pMoveMgr ? g_pMoveMgr->GetObject() : NULL;
		LTVector vMe, vP1;
		if (s.hBody && hP1)
		{
			g_pLTClient->GetObjectPos(s.hBody, &vMe);
			g_pLTClient->GetObjectPos(hP1, &vP1);
		}
		switch (s_nStep)
		{
		case 0:
			if (s.fAge < 3.0f)
				return "tp-wait";
			Log("test teleport player 1 at %.1fs: p1=%.0f,%.0f,%.0f p2 %.0f units away\n", t, vP1.x, vP1.y, vP1.z,
				vMe.Dist(vP1));
			{
				CAutoMessage cMsg;
				cMsg.Writeuint8(MID_CONSOLE_TRIGGER);
				cMsg.WriteString("Player");
				cMsg.WriteString("TELEPORT TeleportPoint00");	// Docks' own, as its script sends it
				g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
			}
			break;
		case 1:
			if (dt < 3.0)
				return "tp-after";
			Log("test after teleport: p1=%.0f,%.0f,%.0f p2=%.0f,%.0f,%.0f, %.0f units apart\n", vP1.x, vP1.y, vP1.z,
				vMe.x, vMe.y, vMe.z, vMe.Dist(vP1));
			break;
		default:
			return dt < 6.0 ? "tp-walk" : "tp-done";
		}
		++s_nStep;
		s_fStepAt = t;
		return "tp-step";
	}

	// Test runs, +SplitBot 21 (Moody): the level's first dream, started and ended by its own triggers
	// (DreamTrigger01 ON, DreamExitLookAtTrigger LOOKAT); player 2 walks about in it. Real seconds.
	static void SendTrigger(const char* pszObject, const char* pszMsg)
	{
		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_CONSOLE_TRIGGER);
		cMsg.WriteString(pszObject);
		cMsg.WriteString(pszMsg);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	// "Object|MESSAGE;Object|MESSAGE" from an environment variable, or the default.
	static void SendTriggers(const char* pszVar, const char* pszDefault)
	{
		char sz[512];
		if (!SplitTestEnv(pszVar, sz, LTARRAYSIZE(sz)))
			LTStrCpy(sz, pszDefault, LTARRAYSIZE(sz));
		for (char* pszItem = strtok(sz, ";"); pszItem; pszItem = strtok(NULL, ";"))
		{
			char* pszBar = strchr(pszItem, '|');
			if (!pszBar)
				continue;
			*pszBar = 0;
			Log("test trigger %s %s\n", pszItem, pszBar + 1);
			SendTrigger(pszItem, pszBar + 1);
		}
	}

	static const char* DreamScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0, s_fLog = 0.0;
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		HOBJECT hP1 = g_pMoveMgr ? g_pMoveMgr->GetObject() : NULL;
		if (t >= s_fLog && s.hBody && hP1)
		{
			s_fLog = t + 1.0;
			LTVector vMe, vP1;
			g_pLTClient->GetObjectPos(s.hBody, &vMe);
			g_pLTClient->GetObjectPos(hP1, &vP1);
			Log("dream t=%.1f step=%d p1=%.0f,%.0f,%.0f apart=%.0f slowmo=%d p1move=%d riding=%d p2flash=%d\n", t, s_nStep,
				vP1.x, vP1.y, vP1.z, vMe.Dist(vP1), g_pPlayerMgr->IsInSlowMo() ? 1 : 0,
				g_pPlayerMgr->IsPlayerMovementAllowed() ? 1 : 0, s.bRiding ? 1 : 0,
				SplitFlash::s_pLight && SplitFlash::s_pLight->IsOn() ? 1 : 0);
		}
		switch (s_nStep)
		{
		case 0:
			if (s.fAge < 3.0f)
				return "dream-wait";
			raw.nButtons = SplitPad::kUp;		// player 2's flashlight on: the dream must turn it off
			break;
		case 1:
			if (dt < 1.0)
				return "dream-light";
			Log("test dream start at %.1fs\n", t);
			SendTriggers("FEAR_SPLIT_DREAM_IN", "DreamTrigger01|ON");
			break;
		case 2:
			if (dt < 15.0)
			{
				if (fmod(dt, 6.0) > 3.0)
					raw.nLY = 24000;			// walk a bit, then stop
				if (fmod(dt, 8.0) < 1.0)
					raw.nButtons = SplitPad::kUp;	// try the flashlight
				return "dream-in";
			}
			Log("test dream exit at %.1fs\n", t);
			// Moody: the dream unlocks its exit on its own, later.
			SendTriggers("FEAR_SPLIT_DREAM_OUT", "DreamExitLookAtTrigger|UNLOCK;DreamExitLookAtTrigger|LOOKAT");
			break;
		case 3:
			if (dt < 12.0)
				return "dream-out";
			break;
		default:
			return dt < 4.0 ? "dream-after" : "dream-done";
		}
		++s_nStep;
		s_fStepAt = t;
		return "dream-step";
	}

	// Test runs, +SplitBot 18: is the slow-mo look tied to player 1's spot? Player 2 walks away, turns
	// back to face player 1, then slow-mo on (8 s, for screenshots) and off. Real seconds.
	static const char* SlowMoFarScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0, s_fLog = 0.0;
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		if (t >= s_fLog && s.hBody && g_pMoveMgr && g_pMoveMgr->GetObject())
		{
			s_fLog = t + 1.0;
			LTVector vMe, vP1;
			g_pLTClient->GetObjectPos(s.hBody, &vMe);
			g_pLTClient->GetObjectPos(g_pMoveMgr->GetObject(), &vP1);
			Log("far t=%.1f step=%d dist=%.0f yaw=%.2f slowmo=%d\n", t, s_nStep, vMe.Dist(vP1), s.fYaw,
				g_pPlayerMgr->IsInSlowMo() ? 1 : 0);
		}
		switch (s_nStep)
		{
		case 0:
			if (s.fAge < 3.0f)
				return "far-wait";
			break;
		case 1:
			if (dt < 3.0) { raw.nLY = 32767; return "far-walk"; }
			break;
		case 2:		// turn until facing back (yaw moved by about pi)
			{
				static float s_fYaw0 = s.fYaw;
				float d = fabsf(s.fYaw - s_fYaw0);
				while (d > MATH_PI * 2.0f) d -= MATH_PI * 2.0f;
				if (dt < 10.0 && fabsf(d - MATH_PI) > 0.15f) { raw.nRX = 20000; return "far-turn"; }
			}
			break;
		case 3:
			if (dt < 1.0 || (s.fSlowMoMax > 0.0f && s.fSlowMo < s.fSlowMoMax * 0.95f && t < 60.0))
				return "far-wait-full";
			raw.nButtons = SplitPad::kRB;
			Log("test p2 slowmo on (far) at %.1fs\n", t);
			break;
		case 4:
			if (dt < 8.0)
				return "far-slowmo";
			raw.nButtons = SplitPad::kRB;
			Log("test p2 slowmo off (far) at %.1fs\n", t);
			break;
		default:
			return dt < 4.0 ? "far-after" : "far-done";
		}
		++s_nStep;
		s_fStepAt = t;
		return "far-step";
	}

	// Test runs, +SplitBot 16: player 2's flashlight on, off, on until the battery is empty, a press
	// while empty, then on again and down. Real seconds.
	static const char* FlashScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0;
		static double s_fWall = 0.0, s_fStepAt = 0.0, s_fLog = 0.0;
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const double t = s_fWall, dt = s_fWall - s_fStepAt;
		const bool bOn = SplitFlash::s_pLight && SplitFlash::s_pLight->IsOn();
		if (t >= s_fLog)
		{
			s_fLog = t + 1.0;
			Log("flash t=%.1f on=%d charge=%.2f/%.2f p1on=%d p1charge=%.2f\n", t, bOn ? 1 : 0, SplitFlash::s_fCharge,
				SplitFlash::s_fMax, g_pPlayerMgr->GetFlashLight() && g_pPlayerMgr->GetFlashLight()->IsOn() ? 1 : 0,
				(float)g_pPlayerMgr->GetFlashlightCharge());
		}
		switch (s_nStep)
		{
		case 0:
			if (s.fAge < 3.0f)
				return "flash-wait";
			raw.nButtons = SplitPad::kUp;
			break;
		case 1:
			if (dt < 4.0)
				return "flash-on";
			raw.nButtons = SplitPad::kUp;
			break;
		case 2:
			if (dt < 3.0)
				return "flash-off";
			raw.nButtons = SplitPad::kUp;
			break;
		case 3:
			if (bOn && dt < 90.0)
				return "flash-draining";
			Log("test flashlight went out after %.1fs\n", dt);
			break;
		case 4:
			if (dt < 0.5)
				return "flash-empty";
			raw.nButtons = SplitPad::kUp;		// empty: must stay off
			break;
		case 5:
			if (dt < 1.0)
				return "flash-empty-press";
			Log("test press while empty: on=%d\n", bOn ? 1 : 0);
			break;
		case 6:
			if (SplitFlash::s_fCharge < SplitFlash::s_fMax * 0.3f && dt < 90.0)
				return "flash-recharge";
			raw.nButtons = SplitPad::kUp;
			break;
		case 7:
			if (dt < 2.0)
				return "flash-on-again";
			SendTestHurt(1000.0f);
			break;
		default:
			if (s_nStep == 8 && dt > 1.0)
			{
				Log("test after down: on=%d\n", bOn ? 1 : 0);
				++s_nStep;
			}
			return dt < 4.0 ? "flash-down" : "flash-done";
		}
		++s_nStep;
		s_fStepAt = t;
		return "flash-step";
	}

	// Test runs, +SplitBot 17: screenshots of the lights. 8 s each: both off, player 2's on, player
	// 1's on (player 2's off), both off. Clock time in the log to match the screenshots.
	static const char* FlashLookScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static int s_nStep = 0;
		static double s_fWall = 0.0;
		if (s.fAge > 0.0f)
			s_fWall += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1);
		const int nWant = s.fAge < 3.0f ? 0 : 1 + (int)((s_fWall - 3.0) / 8.0);
		if (nWant > s_nStep && s_nStep < 4)
		{
			s_nStep = nWant;
			SYSTEMTIME st;
			GetLocalTime(&st);
			Flashlight* pP1 = g_pPlayerMgr->GetFlashLight();
			if (s_nStep == 2)
				raw.nButtons = SplitPad::kUp;		// player 2 on
			else if (s_nStep == 3)
			{
				raw.nButtons = SplitPad::kUp;		// player 2 off
				g_pPlayerMgr->OnCommandOn(COMMAND_ID_FLASHLIGHT);
			}
			else if (s_nStep == 4 && pP1 && pP1->IsOn())
				g_pPlayerMgr->OnCommandOn(COMMAND_ID_FLASHLIGHT);
			Log("look step=%d at %02d:%02d:%02d\n", s_nStep, st.wHour, st.wMinute, st.wSecond);
		}
		static const char* s_apszPhase[] = { "look-wait", "look-dark", "look-p2-light", "look-p1-light", "look-done" };
		return s_apszPhase[LTMIN(s_nStep, 4)];
	}

	static void SendRegroup()
	{		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(kSplitMsg_Regroup);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	// Test runs, +SplitBot 7: shoot any character in sight for 20 s, then player 1 for 4 s.
	static const char* HitScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		if (s.fAge < 2.0f)
			return "hit-wait";
		if (s.fAge >= 26.0f)
			return "hit-done";
		HOBJECT hBest = NULL;
		LTVector vBest;
		if (s.fAge >= 22.0f)
		{
			hBest = g_pLTClient->GetClientObject();
			if (hBest)
				g_pLTClient->GetObjectPos(hBest, &vBest);
		}
		else
		{
			float fBest = 1.0e12f;
			// Not GetCharFXList(): that one doesn't hold the AI.
			CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_CHARACTER_ID);
			const int nCount = pList ? pList->GetSize() : 0;
			for (int i = 0; i < nCount; ++i)
			{
				CCharacterFX* pChar = (CCharacterFX*)(*pList)[i];
				HOBJECT hObj = pChar ? pChar->GetServerObj() : NULL;
				if (!hObj || pChar->m_cs.bIsPlayer || pChar->m_cs.bIsDead || !pChar->m_cs.hCurWeaponRecord)
					continue;
				LTVector vAt;
				g_pLTClient->GetObjectPos(hObj, &vAt);
				vAt.y += 25.0f;
				if ((vAt - s.vEye).MagSqr() >= fBest)
					continue;
				HOBJECT hIgnore[] = { s.hBody, s.hServer, hObj, g_pMoveMgr->GetObject(), g_pMoveMgr->GetServerObject(), NULL };
				IntersectQuery query;
				IntersectInfo info;
				query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
				query.m_FilterFn = ObjListFilterFn;
				query.m_pUserData = hIgnore;
				query.m_From = s.vEye;
				query.m_To = vAt;
				// A hit that close to the target is its own hit box or gun.
				if (g_pLTClient->IntersectSegment(query, &info) && (info.m_Point - vAt).Mag() > 90.0f)
					continue;
				fBest = (vAt - s.vEye).MagSqr();
				hBest = hObj;
				vBest = vAt;
			}
		}
		if (!hBest && s.fAge < 22.0f)
		{
			// Nobody in sight: stand player 2 in view of one.
			static DWORD s_nMovedAt = 0;
			if (GetTickCount() - s_nMovedAt < 700)
				return "hit-moved";
			CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_CHARACTER_ID);
			const int nCount = pList ? pList->GetSize() : 0;
			const LTVector aOff[] = { LTVector(220, 0, 0), LTVector(-220, 0, 0), LTVector(0, 0, 220), LTVector(0, 0, -220) };
			static int s_nFrom = 0;
			for (int i = 0; i < nCount; ++i)
			{
				const int n = (i + s_nFrom) % nCount;
				CCharacterFX* pChar = (CCharacterFX*)(*pList)[n];
				HOBJECT hObj = pChar ? pChar->GetServerObj() : NULL;
				if (!hObj || pChar->m_cs.bIsPlayer || pChar->m_cs.bIsDead || !pChar->m_cs.hCurWeaponRecord)
					continue;
				LTVector vAt;
				g_pLTClient->GetObjectPos(hObj, &vAt);
				for (int j = 0; j < 4; ++j)
				{
					HOBJECT hIgnore[] = { s.hBody, s.hServer, hObj, NULL };
					IntersectQuery query;
					IntersectInfo info;
					query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
					query.m_FilterFn = ObjListFilterFn;
					query.m_pUserData = hIgnore;
					query.m_From = vAt;
					query.m_To = vAt + aOff[j] * 1.25f;
					if (g_pLTClient->IntersectSegment(query, &info))
						continue;
					g_pLTClient->SetObjectPos(s.hBody, vAt + aOff[j]);
					s_nFrom = n + 1;
					s_nMovedAt = GetTickCount();
					Log("hit test moved to character %d of %d\n", n, nCount);
					return "hit-moved";
				}
			}
		}
		if (!hBest)
			return "hit-no-target";
		LTVector vDir = vBest - s.vEye;
		if (vDir.MagSqr() < 1.0f)
			return "hit-no-target";
		vDir.Normalize();
		s.fYaw = atan2f(vDir.x, vDir.z);
		s.fPitch = -asinf(LTCLAMP(vDir.y, -1.0f, 1.0f));
		raw.nRT = 255;
		s_fHitDist = (vBest - s.vEye).Mag();
		return s.fAge >= 22.0f ? "hit-partner" : "hit-character";
	}

	// Test runs, +SplitBot 28: screenshots for the mod page. Both players stand together a few metres
	// from an enemy (hostile to the player, alive), face it and fire in turns; a new enemy every 9 s or
	// when this one dies. SplitP1.inl aims player 1 at TestShotTarget.
	static bool s_bShotTarget = false;
	static LTVector s_vShotTarget;

	bool TestShotTarget(LTVector& vAt)
	{
		vAt = s_vShotTarget;
		return s_bShotTarget;
	}

	static bool ShotClear(const LTVector& vFrom, const LTVector& vTo, HOBJECT hIgnore1, HOBJECT hIgnore2)
	{
		HOBJECT hIgnore[] = { s_Seat.hBody, s_Seat.hServer, hIgnore1, hIgnore2, g_pMoveMgr->GetObject(),
			g_pMoveMgr->GetServerObject(), NULL };
		IntersectQuery query;
		IntersectInfo info;
		query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
		query.m_FilterFn = ObjListFilterFn;
		query.m_pUserData = hIgnore;
		query.m_From = vFrom;
		query.m_To = vTo;
		return !g_pLTClient->IntersectSegment(query, &info);
	}

	static bool ShotHostileAlive(HOBJECT hWant, LTVector* pAt)
	{
		CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_CHARACTER_ID);
		const int nCount = pList ? pList->GetSize() : 0;
		for (int i = 0; i < nCount; ++i)
		{
			CCharacterFX* pChar = (CCharacterFX*)(*pList)[i];
			if (pChar && pChar->GetServerObj() == hWant && !pChar->m_cs.bIsDead)
			{
				if (pAt)
					g_pLTClient->GetObjectPos(hWant, pAt);
				return true;
			}
		}
		return false;
	}

	static const char* ShotScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		const double t = s.fAge;
		if (t < 4.0)
			return "shot-wait";
		static double s_fSceneAt = -100.0;
		static HOBJECT s_hTarget = NULL;
		static int s_nFrom = 0;
		LTVector vTarget;
		const bool bAlive = s_hTarget && ShotHostileAlive(s_hTarget, &vTarget);
		if (!bAlive || t - s_fSceneAt > 9.0)
		{
			s_bShotTarget = false;
			CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_CHARACTER_ID);
			const int nCount = pList ? pList->GetSize() : 0;
			const LTVector vUp(0.0f, 30.0f, 0.0f);
			for (int i = 0; i < nCount && !s_bShotTarget; ++i)
			{
				const int n = (i + s_nFrom) % nCount;
				CCharacterFX* pChar = (CCharacterFX*)(*pList)[n];
				HOBJECT hObj = pChar ? pChar->GetServerObj() : NULL;
				if (!hObj || pChar->m_cs.bIsPlayer || pChar->m_cs.bIsDead ||
					pChar->m_cs.eCrosshairPlayerStance != kCharStance_Hate)
					continue;
				LTVector vEnemy;
				g_pLTClient->GetObjectPos(hObj, &vEnemy);
				for (int j = 0; j < 8; ++j)
				{
					const float fAng = (float)j * MATH_PI * 0.25f;
					const LTVector vDir(sinf(fAng), 0.0f, cosf(fAng));
					const LTVector vRight(vDir.z, 0.0f, -vDir.x);
					const LTVector vP2 = vEnemy + vDir * 420.0f;
					const LTVector vP1 = vP2 + vRight * 95.0f;
					// Clear from the enemy to both spots, between the spots, and floor under both.
					if (!ShotClear(vEnemy + vUp, vP2 + vUp, hObj, NULL) || !ShotClear(vEnemy + vUp, vP1 + vUp, hObj, NULL) ||
						!ShotClear(vP2 + vUp, vP1 + vUp, hObj, NULL) ||
						ShotClear(vP2, vP2 - LTVector(0.0f, 150.0f, 0.0f), hObj, NULL) ||
						ShotClear(vP1, vP1 - LTVector(0.0f, 150.0f, 0.0f), hObj, NULL))
						continue;
					g_pLTClient->SetObjectPos(s.hBody, vP2);
					const float fYaw = atan2f(-vDir.x, -vDir.z);
					CAutoMessage cMsg;
					cMsg.Writeuint8(MID_SPLITSCREEN);
					cMsg.Writeuint8(kSplitMsg_TestP1At);
					cMsg.WriteLTVector(vP1);
					cMsg.Writefloat(fYaw);
					g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
					s_hTarget = hObj;
					vTarget = vEnemy;
					s_bShotTarget = true;
					s_fSceneAt = t;
					s_nFrom = n + 1;
					Log("shot scene: enemy %d of %d, side %d\n", n, nCount, j);
					break;
				}
			}
			if (!s_bShotTarget)
			{
				s_hTarget = NULL;
				return "shot-no-enemy";
			}
		}
		s_vShotTarget = vTarget + LTVector(0.0f, 25.0f, 0.0f);
		s_bShotTarget = true;
		LTVector vDir = s_vShotTarget - s.vEye;
		if (vDir.MagSqr() > 1.0f)
		{
			vDir.Normalize();
			s.fYaw = atan2f(vDir.x, vDir.z);
			s.fPitch = -asinf(LTCLAMP(vDir.y, -1.0f, 1.0f));
		}
		if (t - s_fSceneAt > 1.5 && fmod(t, 1.6) < 0.8)
			raw.nRT = 255;
		// FEAR_SPLIT_SHOTDOWN: player 2 goes down mid-fight, for one shot of the down state.
		static bool s_bHurt = false;
		char szDown[8];
		if (!s_bHurt && t >= 12.0 && SplitTestEnv("FEAR_SPLIT_SHOTDOWN", szDown, LTARRAYSIZE(szDown)))
		{
			s_bHurt = true;
			SendTestHurt(1000.0f);
			Log("shot test: player 2 knocked down\n");
		}
		return "shot-fight";
	}

	// Test runs, +SplitBot 14: HitScript's moves and aim, never firing: do the AI go for player 2?
	static const char* AggroScript(SplitPad::Raw& raw)
	{
		if (s_Seat.fAge >= 21.0f)
		{
			memset(&raw, 0, sizeof(raw));
			return "aggro-hold";
		}
		const char* psz = HitScript(raw);
		raw.nRT = 0;
		return psz;
	}

	// Test runs, +SplitBot 25: ten jump kicks, every other one running, then the stick must still move
	// player 2. Logs what each animation context plays meanwhile. Real seconds.
	static void LogKickAnims(double t, const char* pszWhy)
	{
		Seat& s = s_Seat;
		const char* aName[] = { "main", "upper", "lower" };
		char szLine[512];
		LTSNPrintF(szLine, LTARRAYSIZE(szLine), "kick t=%.2f %s ground=%d jumped=%d", t, pszWhy,
			s.bOnGround ? 1 : 0, s.bJumped ? 1 : 0);
		size_t n = strlen(szLine);
		for (int i = 0; i < 3; ++i)
		{
			if (!s.apCtx[i])
				continue;
			HMODELANIM hAnim = INVALID_MODEL_ANIM;
			g_pModelLT->GetCurAnim(s.hBody, s.apCtx[i]->GetTrackerID(), hAnim);
			char szAnim[64] = "-";
			if (hAnim != INVALID_MODEL_ANIM)
				g_pModelLT->GetAnimName(s.hBody, hAnim, szAnim, LTARRAYSIZE(szAnim));
			LTSNPrintF(szLine + n, LTARRAYSIZE(szLine) - n, " %s=%s%s", aName[i], szAnim,
				s.apCtx[i]->IsLocked() ? "(L)" : "");
			n = strlen(szLine);
		}
		// What player 1 sees: the server model's main and lower trackers, and their animation times.
		const ANIMTRACKERID aSrv[] = { MAIN_TRACKER, s.apCtx[kLower] ? s.apCtx[kLower]->GetTrackerID() : MAIN_TRACKER };
		for (int i = 0; i < 2 && s.hServer; ++i)
		{
			HMODELANIM hAnim = INVALID_MODEL_ANIM;
			uint32 nTime = 0;
			char szAnim[64] = "-";
			if (g_pModelLT->GetCurAnim(s.hServer, aSrv[i], hAnim) == LT_OK && hAnim != INVALID_MODEL_ANIM)
			{
				g_pModelLT->GetAnimName(s.hServer, hAnim, szAnim, LTARRAYSIZE(szAnim));
				g_pModelLT->GetCurAnimTime(s.hServer, aSrv[i], nTime);
			}
			LTSNPrintF(szLine + n, LTARRAYSIZE(szLine) - n, " srv%s=%s@%u", i ? "lower" : "main", szAnim, nTime);
			n = strlen(szLine);
		}
		// The non-local version of the lower body's animation (what others should see), if any.
		if (s.apCtx[kLower] && s.apCtx[kLower]->IsEnabled())
		{
			CAnimationProps props;
			s.apCtx[kLower]->GetCurrentProps(&props);
			props.Set(kAPG_Client, kAP_CLIENT_NonLocal);
			const HMODELANIM hNon = s.apCtx[kLower]->GetAni(props, false);
			char szNon[64] = "none";
			if (hNon != INVALID_MODEL_ANIM)
				g_pModelLT->GetAnimName(s.hBody, hNon, szNon, LTARRAYSIZE(szNon));
			LTSNPrintF(szLine + n, LTARRAYSIZE(szLine) - n, " nonlocal-lower=%s", szNon);
			n = strlen(szLine);
		}
		// Weight sets: which bones each tracker moves, on player 2's body and on the server copy.
		for (int i = 1; i < 3 && s.hServer; ++i)
		{
			if (!s.apCtx[i])
				continue;
			const ANIMTRACKERID nId = s.apCtx[i]->GetTrackerID();
			HMODELWEIGHTSET hMine = INVALID_MODEL_WEIGHTSET, hSrv = INVALID_MODEL_WEIGHTSET;
			g_pModelLT->GetWeightSet(s.hBody, nId, hMine);
			const LTRESULT r = g_pModelLT->GetWeightSet(s.hServer, nId, hSrv);
			LTSNPrintF(szLine + n, LTARRAYSIZE(szLine) - n, " ws%s=%u/%u%s", aName[i], (uint32)hMine, (uint32)hSrv,
				r == LT_OK ? "" : "(no tracker)");
			n = strlen(szLine);
		}
		LTRotation rBody, rSrv;
		g_pLTClient->GetObjectRotation(s.hBody, &rBody);
		if (s.hServer)
			g_pLTClient->GetObjectRotation(s.hServer, &rSrv);
		LTSNPrintF(szLine + n, LTARRAYSIZE(szLine) - n, " yaw=%.2f bodyyaw=%.2f srvyaw=%.2f", s.fYaw,
			Eul_FromQuat(rBody, EulOrdYXZr).x, Eul_FromQuat(rSrv, EulOrdYXZr).x);
		n = strlen(szLine);
		Log("%s action=%s cam=%d\n", szLine, AnimPropUtils::String(SplitGun::s.eAction), s.bAnimCam ? 1 : 0);
	}

	// Test runs, +SplitBot 26: player 1 watches from behind while player 2 runs forward, strafes, runs
	// back, walks forward; logs both sides' animations and facing.
	static void PlaceP1Behind()
	{
		Seat& s = s_Seat;
		LTVector vMe;
		g_pLTClient->GetObjectPos(s.hBody, &vMe);
		const LTRotation rMe(0.0f, s.fYaw, 0.0f);
		LTVector vP1 = vMe - rMe.Forward() * 220.0f;
		float fYaw1 = s.fYaw;
		char sz[8];
		if (SplitTestEnv("FEAR_SPLIT_SIDEVIEW", sz, LTARRAYSIZE(sz)))
		{
			// Off to the right of player 2's run, looking across it: the legs from the side.
			vP1 = vMe + rMe.Forward() * 250.0f + rMe.Right() * 330.0f;
			fYaw1 = s.fYaw - MATH_PI * 0.5f;
		}
		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(kSplitMsg_TestP1At);
		cMsg.WriteLTVector(vP1);
		cMsg.Writefloat(fYaw1);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	static const char* RunScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static double s_fLogAt = 0.0;
		static bool s_bPlaced = false;
		const double t = s.fAge;
		if (!s_bPlaced && t >= 4.0)
		{
			s_bPlaced = true;
			PlaceP1Behind();
		}
		const char* psz = "run-wait";
		if (t >= 6.0 && t < 8.0)		{ raw.nLY = 32767; psz = "run-forward"; }
		else if (t >= 9.0 && t < 10.5)	{ raw.nLX = 32767; psz = "run-right"; }
		else if (t >= 11.5 && t < 13.0)	{ raw.nLY = -32767; psz = "run-back"; }
		else if (t >= 14.0 && t < 16.0)	{ raw.nLY = 14000; psz = "walk-forward"; }
		else if (t >= 16.5 && t < 19.0)	{ raw.nLY = 32767; raw.nRX = 16000; psz = "run-turning"; }
		else if (t >= 28.0 && t < 29.0)	{ raw.nButtons = SplitPad::kBack; psz = "regroup"; }
		else if (t >= 30.0 && t < 32.0)	{ raw.nLY = 32767; psz = "run-after-regroup"; }
		else if (t >= 34.0 && t < 34.2)	{ raw.nButtons = SplitPad::kY; psz = "tap-y"; }		// next weapon
		else if (t >= 36.0 && t < 37.0)	{ raw.nButtons = SplitPad::kY; psz = "hold-y"; }	// drop it
		else if (t >= 38.0 && t < 38.1)	{ raw.nButtons = SplitPad::kA; psz = "jump-stand"; }
		else if (t >= 38.1 && t < 40.0)	psz = "jump-stand-air";
		else if (t >= 40.0 && t < 42.0)	{ raw.nLY = 32767; if (t >= 40.5 && t < 40.6) raw.nButtons = SplitPad::kA;
											psz = "jump-run"; }
		else if (t >= 32.0 && t < 43.0)	psz = "run-all-done";
		else if (t >= 19.0)
		{
			// Face player 1 and watch them run (their bot starts at their own 22 s).
			psz = "watch-p1";
			HOBJECT hP1 = g_pLTClient->GetClientObject();
			if (hP1)
			{
				LTVector vMe, vP1;
				g_pLTClient->GetObjectPos(s.hBody, &vMe);
				g_pLTClient->GetObjectPos(hP1, &vP1);
				s.fYaw = atan2f(vP1.x - vMe.x, vP1.z - vMe.z);
				s.fPitch = 0.0f;
			}
		}
		if (((t >= 5.5 && t < 19.5) || (t >= 27.5 && t < 33.0) || (t >= 37.8 && t < 42.5)) && t >= s_fLogAt)
		{
			s_fLogAt = t + 0.1;
			LogKickAnims(t, psz);
		}
		// Player 1 as player 2 sees them: their server object's lower body and facing, and where
		// player 1 looks.
		HOBJECT hP1 = g_pLTClient->GetClientObject();
		if (t >= 19.5 && t < 27.5 && t >= s_fLogAt && hP1)
		{
			s_fLogAt = t + 0.1;
			const ANIMTRACKERID nLower = s.apCtx[kLower] ? s.apCtx[kLower]->GetTrackerID() : MAIN_TRACKER;
			HMODELANIM hAnim = INVALID_MODEL_ANIM, hMain = INVALID_MODEL_ANIM;
			char szLower[64] = "-", szMain[64] = "-";
			uint32 nTime = 0;
			if (g_pModelLT->GetCurAnim(hP1, nLower, hAnim) == LT_OK && hAnim != INVALID_MODEL_ANIM)
			{
				g_pModelLT->GetAnimName(hP1, hAnim, szLower, LTARRAYSIZE(szLower));
				g_pModelLT->GetCurAnimTime(hP1, nLower, nTime);
			}
			if (g_pModelLT->GetCurAnim(hP1, MAIN_TRACKER, hMain) == LT_OK && hMain != INVALID_MODEL_ANIM)
				g_pModelLT->GetAnimName(hP1, hMain, szMain, LTARRAYSIZE(szMain));
			LTRotation rP1;
			g_pLTClient->GetObjectRotation(hP1, &rP1);
			const float fCam = Eul_FromQuat(g_pPlayerMgr->GetPlayerCamera()->GetCameraRotation(), EulOrdYXZr).x;
			HMODELANIM hBodyLower = INVALID_MODEL_ANIM;
			char szBody[64] = "-";
			HOBJECT hP1Body = g_pMoveMgr->GetObject();
			if (hP1Body && g_pModelLT->GetCurAnim(hP1Body, nLower, hBodyLower) == LT_OK && hBodyLower != INVALID_MODEL_ANIM)
				g_pModelLT->GetAnimName(hP1Body, hBodyLower, szBody, LTARRAYSIZE(szBody));
			char szUpper[64] = "-", szOwnUpper[64] = "-";
			const ANIMTRACKERID nUpper = s.apCtx[kUpper] ? s.apCtx[kUpper]->GetTrackerID() : MAIN_TRACKER;
			HMODELANIM hUp = INVALID_MODEL_ANIM;
			if (g_pModelLT->GetCurAnim(hP1, nUpper, hUp) == LT_OK && hUp != INVALID_MODEL_ANIM)
				g_pModelLT->GetAnimName(hP1, hUp, szUpper, LTARRAYSIZE(szUpper));
			hUp = INVALID_MODEL_ANIM;
			if (hP1Body && g_pModelLT->GetCurAnim(hP1Body, nUpper, hUp) == LT_OK && hUp != INVALID_MODEL_ANIM)
				g_pModelLT->GetAnimName(hP1Body, hUp, szOwnUpper, LTARRAYSIZE(szOwnUpper));
			Log("p1seen t=%.2f own-lower=%s srvmain=%s srvlower=%s@%u own-upper=%s srvupper=%s srvyaw=%.2f camyaw=%.2f\n", t,
				szBody, szMain, szLower, nTime, szOwnUpper, szUpper, Eul_FromQuat(rP1, EulOrdYXZr).x, fCam);
		}
		return psz;
	}

	static const char* KickScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		static double s_fLogAt = 0.0, s_fMoveAt = -1.0;
		static LTVector s_vBefore;
		// Player 2's age: it doesn't run during rides and scenes, when there's no control.
		const double t = s.fAge;
		const double k = t - 6.0;
		static bool s_bPlaced = false;
		if (!s_bPlaced && t >= 4.0)
		{
			// Player 1 a few steps behind player 2, facing the same way: their view shows the kicks.
			s_bPlaced = true;
			LTVector vMe;
			g_pLTClient->GetObjectPos(s.hBody, &vMe);
			const LTVector vP1 = vMe - LTRotation(0.0f, s.fYaw, 0.0f).Forward() * 220.0f;
			CAutoMessage cMsg;
			cMsg.Writeuint8(MID_SPLITSCREEN);
			cMsg.Writeuint8(kSplitMsg_TestP1At);
			cMsg.WriteLTVector(vP1);
			cMsg.Writefloat(s.fYaw);
			g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
		}
		if (k < 0.0)
			return "kick-wait";
		const int nKick = (int)(k / 2.5);
		if (nKick < 10)
		{
			const double u = k - 2.5 * nKick;
			const bool bRun = (nKick & 1) != 0;
			if (bRun && u < 1.0)
				raw.nLY = 32767;
			if (u < 0.1)
				raw.nButtons = SplitPad::kA;
			else if (u >= 0.25 && u < 0.35)
				raw.nButtons = SplitPad::kRThumb;
			if (t >= s_fLogAt)
			{
				s_fLogAt = t + 0.1;
				char szWhy[32];
				LTSNPrintF(szWhy, LTARRAYSIZE(szWhy), "#%d%s u=%.2f", nKick, bRun ? "run" : "idle", u);
				LogKickAnims(t, szWhy);
			}
			return bRun ? "kick-run" : "kick-idle";
		}
		// Afterwards: does the stick still move player 2?
		const double v = k - 25.0;
		if (v < 1.0)
		{
			g_pLTClient->GetObjectPos(s.hBody, &s_vBefore);
			return "kick-settle";
		}
		if (v < 3.0)
		{
			raw.nLY = 32767;
			return "kick-walk";
		}
		if (s_fMoveAt < 0.0)
		{
			s_fMoveAt = t;
			LTVector vNow;
			g_pLTClient->GetObjectPos(s.hBody, &vNow);
			LogKickAnims(t, "after");
			Log("test kicks done: walked %.0f units in 2 s after the kicks\n", vNow.Dist(s_vBefore));
		}
		return "kick-done";
	}

	// Test runs, +SplitBot 10: HitScript's aim, with grenades, blows and kicks instead of the trigger.
	static const char* OffhandScript(SplitPad::Raw& raw)
	{
		const float t = s_Seat.fAge;
		const char* pszHit = HitScript(raw);
		raw.nRT = 0;
		if (t >= 21.3f && t < 21.45f)
		{
			raw.nButtons = SplitPad::kBack;		// a tap: next grenade
			return "off-next-grenade";
		}
		if (t >= 18.0f && t < 21.0f)
		{
			// Kicks need no target: jump, then R3 in the air.
			memset(&raw, 0, sizeof(raw));
			const float u = t - 1.5f * (int)(t / 1.5f);
			if (u < 0.1f)
				raw.nButtons = SplitPad::kA;
			else if (u >= 0.2f && u < 0.3f)
				raw.nButtons = SplitPad::kRThumb;
			return "off-jump-kick";
		}
		const bool bAimed = !strcmp(pszHit, "hit-character") || !strcmp(pszHit, "hit-partner");
		if (!bAimed)
			return pszHit;
		const bool bClose = s_fHitDist < 110.0f;
		if (t < 12.0f || (t >= 22.0f && t < 23.5f))
		{
			if (t >= 8.7f && t < 10.0f)
			{
				raw.nButtons = SplitPad::kLB;	// held: wait, then throw on release
				return "off-cook";
			}
			const float u = t - 2.5f * (int)(t / 2.5f);
			if (u < 0.15f)
			{
				raw.nButtons = SplitPad::kLB;
				return "off-throw";
			}
			return t >= 22.0f ? "off-partner-throw-wait" : "off-throw-wait";
		}
		if (!bClose)
		{
			raw.nLY = 32767;
			return "off-approach";
		}
		const float u = t - 1.2f * (int)(t / 1.2f);
		if (u < 0.1f)
			raw.nButtons = SplitPad::kRThumb;
		return t >= 22.0f ? "off-partner-melee" : "off-melee";
	}

	static void SendUse(HOBJECT hTarget, bool bPickup, bool bSwap)
	{
		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(kSplitMsg_Activate);
		cMsg.WriteObject(hTarget);
		cMsg.Writebool(bPickup);
		cMsg.Writebool(bSwap);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	static bool InSight(HOBJECT hTarget, const LTVector& vTo)
	{
		Seat& s = s_Seat;
		HOBJECT hIgnore[] = { s.hBody, s.hServer, hTarget, g_pMoveMgr->GetObject(), g_pMoveMgr->GetServerObject(), NULL };
		IntersectQuery query;
		IntersectInfo info;
		query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
		query.m_FilterFn = ObjListFilterFn;
		query.m_pUserData = hIgnore;
		query.m_From = s.vEye;
		query.m_To = vTo;
		return !g_pLTClient->IntersectSegment(query, &info);
	}

	// The pickup player 2 looks at, as CPlayerMgr's pickup detector picks one: within PickupDistance,
	// a 30 degree cone and in sight.
	static CPickupItemFX* UsablePickup()
	{
		Seat& s = s_Seat;
		const LTVector vForward = LTRotation(s.fPitch, s.fYaw, 0.0f).Forward();
		const float fReach = GetConsoleFloat("PickupDistance", 100.0f) + 40.0f;
		const float fCone = cosf(DEG2RAD(15.0f));
		CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_PICKUPITEM_ID);
		const int nCount = pList ? pList->GetSize() : 0;
		CPickupItemFX* pBest = NULL;
		float fBest = -2.0f;
		for (int i = 0; i < nCount; ++i)
		{
			CPickupItemFX* pFX = (CPickupItemFX*)(*pList)[i];
			HOBJECT hObj = pFX ? pFX->GetServerObj() : NULL;
			uint32 nFlags = 0;
			if (!hObj || pFX->IsLocked() || g_pCommonLT->GetObjectFlags(hObj, OFT_Flags, nFlags) != LT_OK ||
				!(nFlags & FLAG_VISIBLE))
			{
				continue;
			}
			LTVector vAt;
			g_pLTClient->GetObjectPos(hObj, &vAt);
			const LTVector vTo = vAt - s.vEye;
			const float fDist = vTo.Mag();
			if (fDist > fReach || fDist < 0.01f)
				continue;
			const float fDot = vTo.Dot(vForward) / fDist;
			if (fDot < fCone || fDot <= fBest || !InSight(hObj, vAt))
				continue;
			fBest = fDot;
			pBest = pFX;
		}
		return pBest;
	}

	// X: Use on what player 2 looks at, as for player 1. Returns false when there's nothing to use,
	// so X reloads instead.
	static bool TryUse()
	{
		Seat& s = s_Seat;
		if (CPickupItemFX* pPickup = UsablePickup())
		{
			SendUse(pPickup->GetServerObj(), true, pPickup->IsMustSwap());
			Log("use pickup %s swap=%d\n", pPickup->GetTypeRecord() ? g_pLTDatabase->GetRecordName(pPickup->GetTypeRecord()) : "?",
				pPickup->IsMustSwap() ? 1 : 0);
			return true;
		}
		const LTVector vForward = LTRotation(s.fPitch, s.fYaw, 0.0f).Forward();
		HOBJECT hIgnore[] = { s.hBody, s.hServer, g_pMoveMgr->GetObject(), g_pMoveMgr->GetServerObject(), NULL };
		IntersectQuery query;
		IntersectInfo info;
		query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
		query.m_FilterFn = ObjListFilterFn;
		query.m_pUserData = hIgnore;
		query.m_From = s.vEye;
		query.m_To = s.vEye + vForward * (GetConsoleFloat("ActivationDistance", 100.0f) + 35.0f);
		if (!g_pLTClient->IntersectSegment(query, &info) || !info.m_hObject || IsMainWorld(info.m_hObject))
			return false;
		uint32 nUser = 0;
		g_pCommonLT->GetObjectFlags(info.m_hObject, OFT_User, nUser);
		if (!(nUser & USRFLG_CAN_ACTIVATE))
			return false;
		SendUse(info.m_hObject, false, false);
		Log("use object\n");
		return true;
	}

	// Test runs, +SplitBot 11: player 2 goes to each pickup in turn, walks over it, then presses Use.
	static const char* PickupScript(SplitPad::Raw& raw)
	{
		Seat& s = s_Seat;
		memset(&raw, 0, sizeof(raw));
		if (s.fAge < 2.0f)
			return "pick-wait";
		// Every 25 s: hurt, then a medkit once one has been picked up.
		static int s_nHurts = 0;
		if (s.fAge >= 25.0f * (s_nHurts + 1))
		{
			++s_nHurts;
			SendTestHurt(140.0f);
			Log("test hurt 140 medkits=%d\n", (int)s.nMedkits);
		}
		if (s_nHurts > 0 && s.fAge >= 25.0f * s_nHurts + 1.5f && s.fAge < 25.0f * s_nHurts + 1.7f)
		{
			raw.nButtons = SplitPad::kDown;
			return "pick-medkit";
		}
		static LTObjRef s_hGoal;
		static float s_fGoalTime;
		static LTObjRef s_aDone[64];
		static int s_nDone;
		if (s_hGoal)
		{
			LTVector vAt, vPos;
			g_pLTClient->GetObjectPos(s_hGoal, &vAt);
			g_pLTClient->GetObjectPos(s.hBody, &vPos);
			uint32 nFlags = 0;
			g_pCommonLT->GetObjectFlags(s_hGoal, OFT_Flags, nFlags);
			s_fGoalTime += 1.0f / 60.0f;
			const bool bGone = !(nFlags & FLAG_VISIBLE);
			if (bGone || s_fGoalTime > 6.0f)
			{
				Log("pickup goal %s after %.1fs\n", bGone ? "gone" : "still there", s_fGoalTime);
				if (s_nDone < 64)
					s_aDone[s_nDone++] = s_hGoal;
				s_hGoal = NULL;
				return "pick-next";
			}
			LTVector vTo = vAt - s.vEye;
			s.fYaw = atan2f(vTo.x, vTo.z);
			s.fPitch = LTCLAMP(-asinf(LTCLAMP(vTo.y / LTMAX(vTo.Mag(), 1.0f), -1.0f, 1.0f)), -1.2f, 1.2f);
			vTo.y = 0.0f;
			if (s_fGoalTime < 3.0f && vTo.Mag() > 20.0f)
			{
				raw.nLY = 20000;
				return "pick-walk";
			}
			// Walked over it and it's still there: a full slot, so Use it (a swap).
			const float u = s_fGoalTime - 1.0f * (int)s_fGoalTime;
			if (u < 0.1f)
				raw.nButtons = SplitPad::kX;
			return "pick-use";
		}
		CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_PICKUPITEM_ID);
		const int nCount = pList ? pList->GetSize() : 0;
		LTVector vPos;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		float fBest = 1.0e12f;
		CPickupItemFX* pBest = NULL;
		for (int i = 0; i < nCount; ++i)
		{
			CPickupItemFX* pFX = (CPickupItemFX*)(*pList)[i];
			HOBJECT hObj = pFX ? pFX->GetServerObj() : NULL;
			uint32 nFlags = 0;
			if (!hObj || pFX->IsLocked())
				continue;
			g_pCommonLT->GetObjectFlags(hObj, OFT_Flags, nFlags);
			if (!(nFlags & FLAG_VISIBLE))
				continue;
			bool bDone = false;
			for (int n = 0; n < s_nDone; ++n)
				bDone |= s_aDone[n] == hObj;
			LTVector vAt;
			g_pLTClient->GetObjectPos(hObj, &vAt);
			if (!bDone && (vAt - vPos).MagSqr() < fBest)
			{
				fBest = (vAt - vPos).MagSqr();
				pBest = pFX;
			}
		}
		if (!pBest)
			return "pick-none";
		s_hGoal = pBest->GetServerObj();
		s_fGoalTime = 0.0f;
		// FEAR_SPLIT_P1TAKES: player 1 takes the boosters instead, to test sharing the other way.
		char szP1[8];
		const char* pszType = pBest->GetTypeRecord() ? g_pLTDatabase->GetRecordName(pBest->GetTypeRecord()) : "";
		if (SplitTestEnv("FEAR_SPLIT_P1TAKES", szP1, LTARRAYSIZE(szP1)) && strstr(pszType, "Max"))
		{
			CAutoMessage cMsg;
			cMsg.Writeuint8(MID_SPLITSCREEN);
			cMsg.Writeuint8(kSplitMsg_TestP1Use);
			cMsg.WriteObject(s_hGoal);
			g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
			Log("pickup goal %s: player 1 takes it\n", pszType);
			if (s_nDone < 64)
				s_aDone[s_nDone++] = s_hGoal;
			s_hGoal = NULL;
			return "pick-p1-takes";
		}
		LTVector vAt;
		g_pLTClient->GetObjectPos(s_hGoal, &vAt);
		Log("pickup goal %s at %.0f,%.0f,%.0f dist=%.0f\n",
			pBest->GetTypeRecord() ? g_pLTDatabase->GetRecordName(pBest->GetTypeRecord()) : "?",
			vAt.x, vAt.y, vAt.z, sqrtf(fBest));
		// Start a step away, on the far side from player 2, so the walk crosses it.
		LTVector vFrom = vPos - vAt;
		vFrom.y = 0.0f;
		if (vFrom.MagSqr() < 1.0f)
			vFrom.Init(1.0f, 0.0f, 0.0f);
		vFrom.Normalize();
		g_pLTClient->SetObjectPos(s.hBody, LTVector(vAt.x, vAt.y + 20.0f, vAt.z) + vFrom * 70.0f);
		return "pick-start";
	}

	static void ReadPad(SplitPad::State& pad, const char*& pszPhase)
	{
		SplitPad::Raw raw;
		bool bConnected;
		pszPhase = "pad";
		if (s_szLog[0] && s_vtBot.GetFloat() != 0.0f)
		{
			const int nBot = (int)s_vtBot.GetFloat();
			if (nBot == 5)
				pszPhase = SplitPad::PoseScript(s_Seat.fAge, 2, raw);
			else if (nBot == 8)
				pszPhase = SplitPad::AllGunsScript(s_Seat.fAge, raw);
			else if (nBot == 9)
				pszPhase = SplitPad::RateScript(s_Seat.fAge, raw);
			else if (nBot == 7)
				pszPhase = HitScript(raw);
			else if (nBot == 10)
				pszPhase = OffhandScript(raw);
			else if (nBot == 11)
				pszPhase = PickupScript(raw);
			else if (nBot == 12)
				pszPhase = DownScript(raw);
			else if (nBot == 13)
				pszPhase = DownP1Script(raw);
			else if (nBot == 14)
				pszPhase = AggroScript(raw);
			else if (nBot == 15)
				pszPhase = SlowMoScript(raw);
			else if (nBot == 16)
				pszPhase = FlashScript(raw);
			else if (nBot == 17)
				pszPhase = FlashLookScript(raw);
			else if (nBot == 18)
				pszPhase = SlowMoFarScript(raw);
			else if (nBot == 19)
				pszPhase = SaveScript(raw);
			else if (nBot == 20)
				pszPhase = TeleportScript(raw);
			else if (nBot == 21)
				pszPhase = DreamScript(raw);
			else if (nBot == 22)
				pszPhase = LadderScript(raw);
			else if (nBot == 23)
				pszPhase = AllLaddersScript(raw);
			else if (nBot == 24)
				pszPhase = ExitScript(raw);
			else if (nBot == 25)
				pszPhase = KickScript(raw);
			else if (nBot == 26)
				pszPhase = RunScript(raw);
			else if (nBot == 28)
				pszPhase = ShotScript(raw);
			else if (nBot == 27)
			{
				// Subtitles on (the test profile has them off), at the size FEAR_SPLIT_SUBSIZE gives.
				static bool s_bSet = false;
				if (!s_bSet)
				{
					s_bSet = true;
					char sz[8];
					WriteConsoleInt("Subtitles", 1);
					if (SplitTestEnv("FEAR_SPLIT_SUBSIZE", sz, LTARRAYSIZE(sz)))
						WriteConsoleInt("SplitSubtitleSize", atoi(sz));
					Log("test subtitles on, size %d\n", GetConsoleInt("SplitSubtitleSize", 1));
				}
				memset(&raw, 0, sizeof(raw));
				pszPhase = "subtitles";
			}
			else if (nBot == 6)
				pszPhase = SplitPad::GunScript(s_Seat.fAge, raw);
			else
				pszPhase = SplitPad::Script(s_Seat.fAge, raw);
			bConnected = true;
		}
		else
		{
			bConnected = SplitMenu::Read((int)s_vtPad.GetFloat(), raw);
		}
		SplitPad::Convert(bConnected, raw, s_Seat.nLastButtons, pad);
	}

	static bool SetDims(const LTVector& vWanted)
	{
		Seat& s = s_Seat;
		LTVector vPos, vVel, vOld = s.vDims, vNew = vWanted;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		g_pPhysicsLT->GetVelocity(s.hBody, &vVel);
		if (g_pPhysicsLT->SetObjectDims(s.hBody, &vNew, SETDIMS_PUSHOBJECTS) != LT_OK)
		{
			g_pPhysicsLT->SetObjectDims(s.hBody, &vOld, 0);
			g_pLTClient->SetObjectPos(s.hBody, vPos);
			return false;
		}
		if (vWanted.y < vOld.y)
		{
			// Dims are half sizes around the centre, so drop the centre to keep the feet planted.
			vPos.y -= vOld.y - vWanted.y + 0.01f;
			g_pPhysicsLT->MoveObject(s.hBody, vPos, 0);
		}
		g_pPhysicsLT->SetVelocity(s.hBody, vVel);
		s.vDims = vWanted;
		return true;
	}

	static bool CanStand()
	{
		Seat& s = s_Seat;
		if (s.vDims.y >= s.vStandDims.y - 0.1f)
			return true;
		LTVector vPos, vOld = s.vDims, vStand = s.vStandDims;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		const bool bFits = g_pPhysicsLT->SetObjectDims(s.hBody, &vStand, SETDIMS_PUSHOBJECTS) == LT_OK;
		g_pPhysicsLT->SetObjectDims(s.hBody, &vOld, 0);
		g_pLTClient->SetObjectPos(s.hBody, vPos);
		return bFits;
	}

	static void UpdateGround()
	{
		Seat& s = s_Seat;
		CollisionInfo info;
		g_pPhysicsLT->GetStandingOn(s.hBody, &info);
		LTVector vVel;
		g_pPhysicsLT->GetVelocity(s.hBody, &vVel);

		s.bOnGround = info.m_hObject && info.m_Plane.m_Normal.y >= 0.707f;
		if (s.bOnGround && info.m_hObject)
		{
			uint32 nUser = 0;
			g_pCommonLT->GetObjectFlags(info.m_hObject, OFT_User, nUser);
			if (nUser & USRFLG_CHARACTER)
				s.bOnGround = false;
		}
		if (s.bJumped && s.bOnGround && vVel.y <= 1.0f)
			s.bJumped = false;
		if (s.bJumped)
			s.bOnGround = false;
	}

	// A condensed CMoveMgr: acceleration from the stick, the same speed caps, jump and slide to stop.
	static void Move(const SplitPad::State& pad, float dt, bool bAllowed)
	{
		Seat& s = s_Seat;
		const float fStick = bAllowed ? sqrtf(pad.fMoveX * pad.fMoveX + pad.fMoveY * pad.fMoveY) : 0.0f;
		const bool bMoving = fStick > 0.01f;

		LTVector vVel, vAccel(0.0f, 0.0f, 0.0f);
		g_pPhysicsLT->GetVelocity(s.hBody, &vVel);

		const LTRotation rYaw(0.0f, s.fYaw, 0.0f);
		float fMax = s.bCrouched ? s.tune.fCrawl : (fStick >= 0.7f ? s.tune.fRun : s.tune.fWalk);
		if (SplitGun::IsAiming())
			fMax = LTMIN(fMax, s.tune.fWalk);
		// A part-pushed stick is a slower walk, as player 1's (stock CMoveMgr scales the push by the
		// stick and friction keeps the speed down). Owner, 2026-11-27: player 2 couldn't walk slowly.
		if (fStick < 0.7f)
			fMax *= LTMAX(0.2f, fStick / 0.7f);
		if (SplitPose::s_fAngle != 0.0f)
			fMax *= 0.5f;		// CMoveMgr halves it while leaning
		if (bMoving)
		{
			LTVector vDir = rYaw.Forward() * pad.fMoveY + rYaw.Right() * pad.fMoveX;
			vDir.y = 0.0f;
			const float fLen = vDir.Mag();
			if (fLen > 0.001f)
				vAccel = vDir * ((s.tune.fAccel > 0.0f ? s.tune.fAccel : 3000.0f) / fLen * LTMIN(1.0f, fStick / 0.7f) *
					(s.bJumped ? kAirAccel : 1.0f));
		}

		if (s.bOnGround && !bMoving)
		{
			const float fSpeed = sqrtf(vVel.x * vVel.x + vVel.z * vVel.z);
			const float fDrop = dt * s.tune.fRun / 0.1f;
			const float fKeep = (fSpeed > fDrop && fSpeed > 2.0f) ? (fSpeed - fDrop) / fSpeed : 0.0f;
			vVel.x *= fKeep;
			vVel.z *= fKeep;
		}

		const float fSpeed = sqrtf(vVel.x * vVel.x + vVel.z * vVel.z);
		if (fSpeed > fMax && fMax > 0.0f)
		{
			vVel.x *= fMax / fSpeed;
			vVel.z *= fMax / fSpeed;
		}
		if (s.bOnGround && vVel.y < 0.0f)
			vVel.y = 0.0f;
		if (bAllowed && s.bOnGround && !s.bCrouched && (pad.nPressed & SplitPad::kA))
		{
			vVel.y = s.tune.fJump;
			s.bJumped = true;
			s.bOnGround = false;
		}
		g_pPhysicsLT->SetVelocity(s.hBody, vVel);
		g_pPhysicsLT->SetAcceleration(s.hBody, vAccel);

		ILTClientPhysics* pPhysics = (ILTClientPhysics*)g_pPhysicsLT;
		LTVector vOldForce;
		pPhysics->GetGlobalForce(vOldForce);
		pPhysics->SetGlobalForce(LTVector(0.0f, s.tune.fGravity, 0.0f));

		MoveInfo info;
		info.m_hObject = s.hBody;
		info.m_dt = dt;
		pPhysics->UpdateMovement(&info);
		if (info.m_Offset.MagSqr() > 0.0f)
		{
			// Cap this frame's step too, as CMoveMgr::MoveLocalSolidObject does.
			const float fFlat = sqrtf(info.m_Offset.x * info.m_Offset.x + info.m_Offset.z * info.m_Offset.z);
			if (fMax > 0.0f && fFlat > fMax * dt)
			{
				info.m_Offset.x *= fMax * dt / fFlat;
				info.m_Offset.z *= fMax * dt / fFlat;
			}
			LTVector vPos;
			g_pLTClient->GetObjectPos(s.hBody, &vPos);
			const LTVector vTarget = vPos + info.m_Offset;
			pPhysics->MoveObject(s.hBody, vTarget, 0);
			g_pLTClient->GetObjectPos(s.hBody, &vPos);
			if (fabsf(vTarget.y - vPos.y) > s.vDims.y)
			{
				pPhysics->GetVelocity(s.hBody, &vVel);
				vVel.y = 0.0f;
				pPhysics->SetVelocity(s.hBody, vVel);
			}
		}
		pPhysics->SetGlobalForce(vOldForce);
	}

	static void Animate(const SplitPad::State& pad, bool bAllowed)
	{
		Seat& s = s_Seat;
		CAnimationProps props;
		props.Clear();

		const float x = bAllowed ? pad.fMoveX : 0.0f, y = bAllowed ? pad.fMoveY : 0.0f;
		const float fStick = sqrtf(x * x + y * y);
		EnumAnimProp eDir = kAP_None;
		if (fStick > 0.01f)
		{
			const bool bF = y > fStick * 0.38f, bB = y < -fStick * 0.38f;
			const bool bR = x > fStick * 0.38f, bL = x < -fStick * 0.38f;
			if (bF)			eDir = bL ? kAP_MDIR_ForeLeft : (bR ? kAP_MDIR_ForeRight : kAP_MDIR_Forward);
			else if (bB)	eDir = bL ? kAP_MDIR_BackLeft : (bR ? kAP_MDIR_BackRight : kAP_MDIR_Backward);
			else			eDir = bL ? kAP_MDIR_Left : kAP_MDIR_Right;
		}

		// In the air as CMoveMgr/CPlayerBodyMgr do it: Jump plays once (locked) at take-off, Fall loops
		// until the ground, Land plays once. Jump alone looped its short take-off all through the air:
		// player 1 saw player 2 stutter mid-jump (owner, 2026-11-27).
		enum { kAirNone, kAirJump, kAirFall, kAirLand };
		static int s_eAir = kAirNone;
		static bool s_bOurLock = false;
		static double s_fOffGroundAt = -1.0;
		CAnimationContext* pLower = s.apCtx[kLower];
		const double fNowAir = RealTimeTimer::Instance().GetTimerAccumulatedS();
		if (s.bOnGround)
			s_fOffGroundAt = -1.0;
		else if (s_fOffGroundAt < 0.0)
			s_fOffGroundAt = fNowAir;
		const bool bInAir = s.bJumped || !s.bOnGround;
		const bool bFalling = !s.bJumped && s_fOffGroundAt >= 0.0 && fNowAir - s_fOffGroundAt > 0.3;
		bool bLockLower = false;
		const int eAirWas = s_eAir;
		if (SplitLadder::IsClimbing())
			s_eAir = kAirNone;
		else if (s.bJumped && s_eAir != kAirJump && s_eAir != kAirFall)
		{
			s_eAir = kAirJump;
			bLockLower = true;
		}
		else if ((s_eAir == kAirJump || s_eAir == kAirFall) && !bInAir)
		{
			s_eAir = kAirLand;
			bLockLower = true;
		}
		else if (s_eAir == kAirJump && !pLower->IsLocked())
			s_eAir = kAirFall;
		else if (s_eAir == kAirNone && bFalling)
			s_eAir = kAirFall;
		else if (s_eAir == kAirLand && (!pLower->IsLocked() || bInAir))
			s_eAir = kAirNone;
		if (s_eAir != eAirWas)
			Log("seat2 air %d -> %d\n", eAirWas, s_eAir);
		// A kick takes the body: our take-off or landing lock mustn't hold its legs back.
		if (s_bOurLock && (SplitGun::IsKicking() || s_eAir == kAirNone || s_eAir == kAirFall || bLockLower))
		{
			if (pLower->IsLocked())
				pLower->ClearLock();
			s_bOurLock = false;
		}

		EnumAnimProp eMove = kAP_MOV_Idle;
		if (s_eAir == kAirJump)
			eMove = kAP_MOV_Jump;
		else if (s_eAir == kAirFall)
			eMove = kAP_MOV_Fall;
		else if (s_eAir == kAirLand)
			eMove = kAP_MOV_Land;
		else if (eDir != kAP_None)
			eMove = (fStick >= 0.7f && !s.bCrouched && !SplitGun::IsAiming()) ? kAP_MOV_Run : kAP_MOV_Walk;

		props.Set(kAPG_Movement, eMove);
		props.Set(kAPG_MovementDir, eDir);
		props.Set(kAPG_Posture, s.bCrouched ? kAP_POS_Crouch : kAP_POS_Stand);
		props.Set(kAPG_LookContext, kAP_LOOK_Mid);
		props.Set(kAPG_Client, kAP_CLIENT_Local);
		if (SplitGun::WeaponProp() != kAP_None)
			props.Set(kAPG_Weapon, SplitGun::WeaponProp());
		else if (CClientWeapon* pWeapon = g_pClientWeaponMgr ? g_pClientWeaponMgr->GetCurrentClientWeapon() : NULL)
			props.Set(kAPG_Weapon, pWeapon->GetAnimationProperty());	// until the server has said
		SplitGun::AddBodyProps(props);
		CAnimationProps propsUpper = props;
		SplitGun::AddUpperProps(propsUpper);

		// On a ladder: the climbing step as a full-body animation (Player_Main's ladder animations).
		// Which other props they want isn't known, so the first set with an animation wins.
		const EnumAnimProp eLadder = SplitLadder::Action();
		if (eLadder != kAP_None)
		{
			CAnimationProps aTry[3];
			aTry[0] = props;
			aTry[0].Set(kAPG_Action, eLadder);
			aTry[1].Clear();
			aTry[1].Set(kAPG_Action, eLadder);
			aTry[1].Set(kAPG_Posture, kAP_POS_Stand);
			aTry[1].Set(kAPG_Client, kAP_CLIENT_Local);
			aTry[2].Clear();
			aTry[2].Set(kAPG_Action, eLadder);
			static int s_nLogged = -2;
			int nUse = -1;
			for (int i = 0; i < 3 && nUse < 0; ++i)
			{
				if (s.apCtx[kMain]->CountAnimations(aTry[i]) > 0)
					nUse = i;
			}
			if (nUse != s_nLogged)
			{
				s_nLogged = nUse;
				char sz[256];
				aTry[nUse >= 0 ? nUse : 0].GetString(sz, LTARRAYSIZE(sz));
				Log("seat2 ladder animation props set %d: %s\n", nUse, sz);
			}
			if (nUse >= 0)
				props = propsUpper = aTry[nUse];
		}

		for (uint32 i = 0; i < s.nCtx; ++i)
		{
			const CAnimationProps& use = i == kUpper ? propsUpper : props;
			s.apCtx[i]->SetProps(use);
			s.apCtx[i]->Enable();
			// As CPlayerBodyMgr: with several animations for the same props (standing idle: aim and the
			// weapon-inspect fidgets), forget the pick so another plays after this one. Without it the
			// first fidget chosen repeated for good (owner, 2026-11-27).
			if (s.apCtx[i]->CountAnimations(use) > 1)
				s.apCtx[i]->ClearCachedAni();
		}
		if (s_szLog[0])
		{
			static HMODELANIM s_hUpperWas = INVALID_MODEL_ANIM;
			HMODELANIM hUp = INVALID_MODEL_ANIM;
			g_pModelLT->GetCurAnim(s.hBody, s.apCtx[kUpper]->GetTrackerID(), hUp);
			if (hUp != s_hUpperWas)
			{
				s_hUpperWas = hUp;
				char sz[48] = "-";
				if (hUp != INVALID_MODEL_ANIM)
					g_pModelLT->GetAnimName(s.hBody, hUp, sz, LTARRAYSIZE(sz));
				Log("seat2 upper %s at %.2f\n", sz, RealTimeTimer::Instance().GetTimerAccumulatedS());
			}
		}
		if (bLockLower && !SplitGun::IsKicking() && eLadder == kAP_None)
		{
			pLower->ClearLock();		// the same take-off again on the next jump
			pLower->SetProps(props);
			pLower->Lock();
			s_bOurLock = true;
		}

		// A full-body animation overrides upper and lower (CPlayerBodyMgr::UpdateFullBodyAnimation).
		if (s.apCtx[kMain]->CountAnimations(props) > 0)
		{
			ANIM_QUERY_RESULTS result;
			if (s.apCtx[kMain]->FindAnimation(result))
			{
				ANIM_TREE_CACHED cached;
				cached.iAnimation = result.Index.iAnimation;
				cached.iAnimTree = result.Index.iAnimTree;
				cached.Props = result.Props;
				SplitGun::OnFullBody(s.apCtx[kLower]);		// a kick: the whole body plays it
				if (SplitGun::UpperFollowsFullBody() || eLadder != kAP_None)
					s.apCtx[kUpper]->SetCachedAnimation(cached);
				s.apCtx[kLower]->SetCachedAnimation(cached);
			}
		}
		else
		{
			s.apCtx[kMain]->Disable();
		}
		SplitGun::AfterAnimate();

		for (uint32 i = 0; i < s.nCtx; ++i)
			s.apCtx[i]->Update();

		// The animation decides the collision box, as for player 1.
		HMODELANIM hAnim = INVALID_MODEL_ANIM;
		g_pModelLT->GetCurAnim(s.hBody, s.apCtx[kLower]->GetTrackerID(), hAnim);
		if (hAnim != INVALID_MODEL_ANIM && hAnim != s.hDimsAnim)
		{
			LTVector vWanted(0.0f, 0.0f, 0.0f);
			g_pModelLT->GetModelAnimUserDims(s.hBody, hAnim, &vWanted);
			const bool bWrongPosture = s.bCrouched && vWanted.y > s.vDims.y && s.vDims.y < s.vStandDims.y;
			if (vWanted.y > 1.0f && !bWrongPosture && (vWanted.NearlyEquals(s.vDims, 0.1f) || SetDims(vWanted)))
			{
				s.hDimsAnim = hAnim;
				if (!s.bCrouched && !s.bJumped)
					s.vStandDims = vWanted;
			}
		}
	}

	static void UpdateEye()
	{
		Seat& s = s_Seat;
		g_pModelLT->DirtyAllNodeTransforms(s.hBody);
		HMODELSOCKET hSocket = INVALID_MODEL_SOCKET;
		g_pModelLT->GetSocket(s.hBody, "Camera", hSocket);
		LTTransform t;
		s.bEyeSock = hSocket != INVALID_MODEL_SOCKET &&
			g_pModelLT->GetSocketTransform(s.hBody, hSocket, t, true) == LT_OK;
		if (s.bEyeSock)
		{
			s.vEye = t.m_vPos;
			s.rEyeSock = t.m_rRot;
		}
		else
		{
			g_pLTClient->GetObjectPos(s.hBody, &s.vEye);
			s.vEye.y += s.vDims.y * 0.75f;
		}
	}

	// The camera descriptor of what the body plays, in CPlayerBodyMgr::UpdateCameraType's order.
	static EnumAnimDesc CameraDesc()
	{
		Seat& s = s_Seat;
		const int aOrder[] = { kMain, kLower, kUpper, kCustom };
		for (int i = 0; i < 4; ++i)
		{
			const int c = aOrder[i];
			if (c >= (int)s.nCtx || !s.apCtx[c] || !s.apCtx[c]->IsEnabled())
				continue;
			const EnumAnimDesc e = s.apCtx[c]->GetDescriptor(kADG_Camera);
			if (e == kAD_CAM_Rotation || e == kAD_CAM_RotationAim)
				return e;
		}
		return kAD_None;
	}

	// As CPlayerCamera::UpdateCameraAttached: while the animation drives the camera, the view blends
	// (AttachedCamIntrepolationRate, 0.1 s) into the Camera socket's rotation; afterwards it stays
	// where the animation left it.
	static void UpdateAnimCamera()
	{
		Seat& s = s_Seat;
		const bool bAnim = s.bEyeSock && !s.bRiding && CameraDesc() != kAD_None;
		const double fNow = RealTimeTimer::Instance().GetTimerAccumulatedS();
		if (bAnim && !s.bAnimCam)
		{
			s.rCamSnap = LTRotation(s.fPitch, s.fYaw, SplitPose::CameraRoll());
			s.fCamBlendAt = fNow;
			Log("seat2 camera follows the animation\n");
		}
		if (bAnim)
		{
			const float fRate = LTMAX(GetConsoleFloat("AttachedCamIntrepolationRate", 0.1f), 0.01f);
			const float f = (float)((fNow - s.fCamBlendAt) / fRate);
			s.rView = s.rEyeSock;
			if (f < 1.0f)
				s.rView.Slerp(s.rCamSnap, s.rEyeSock, 0.5f - 0.5f * cosf(f * MATH_PI));
		}
		else if (s.bAnimCam)
		{
			const EulerAngles e = Eul_FromQuat(s.rView, EulOrdYXZr);
			s.fYaw = e.x;
			s.fPitch = LTCLAMP(e.y, -kMaxPitch, kMaxPitch);
			Log("seat2 camera back to the stick at yaw=%.2f pitch=%.2f\n", s.fYaw, s.fPitch);
		}
		s.bAnimCam = bAnim;
	}

	static void SendMove()
	{
		Seat& s = s_Seat;
		LTVector vPos, vVel;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		g_pPhysicsLT->GetVelocity(s.hBody, &vVel);

		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(kSplitMsg_Move);
		cMsg.Writeuint8(s.nCode);
		cMsg.WriteLTVector(vPos);
		cMsg.WriteLTVector(vVel);
		cMsg.Writebool(s.bOnGround);
		cMsg.Writefloat(s.fPitch);
		cMsg.Writefloat(s.fYaw);
		cMsg.WriteLTVector(s.vEye);
		cMsg.Writebool(s.bCrouched);
		cMsg.Writefloat(SplitPose::s_fAngle);

		// The animations, in CPlayerObj::ClientAnimationUpdate's format, only when they changed, as
		// CPlayerMgr sends player 1's (AreMessagesEqual): setting them on the server every frame kept
		// restarting one-shot animations there (player 1 saw player 2's kicks stutter).
		struct Track
		{
			uint32 nId, hSet, bEnabled, hAnim, bLoop;
			float fRate;
		};
		Track aNow[kNumCtx];
		memset(aNow, 0, sizeof(aNow));
		for (uint32 i = 0; i < s.nCtx; ++i)
		{
			CAnimationContext& ctx = *s.apCtx[i];
			Track& tr = aNow[i];
			tr.nId = ctx.GetTrackerID();
			tr.hSet = INVALID_MODEL_WEIGHTSET;
			if (tr.nId != MAIN_TRACKER)
			{
				HMODELWEIGHTSET hSet = INVALID_MODEL_WEIGHTSET;
				g_pModelLT->GetWeightSet(s.hBody, (ANIMTRACKERID)tr.nId, hSet);
				tr.hSet = hSet;
			}
			tr.bEnabled = ctx.IsEnabled() ? 1 : 0;
			if (tr.bEnabled)
			{
				// What others see: the non-local ("mp") version where there is one, as multiplayer
				// sends (CPlayerBodyMgr::WriteAnimationInfo). The local ones are for the first-person
				// camera; from outside their legs looked sideways.
				CAnimationProps props;
				ctx.GetCurrentProps(&props);
				props.Set(kAPG_Client, kAP_CLIENT_NonLocal);
				static int s_nLocal = -1;		// test switch FEAR_SPLIT_LOCALANIM: the old (local) ones
				if (s_nLocal < 0)
				{
					char sz[8];
					s_nLocal = SplitTestEnv("FEAR_SPLIT_LOCALANIM", sz, LTARRAYSIZE(sz)) ? 1 : 0;
				}
				HMODELANIM hAnim = s_nLocal ? INVALID_MODEL_ANIM : ctx.GetAni(props, false);
				if (hAnim == INVALID_MODEL_ANIM)
					g_pModelLT->GetCurAnim(s.hBody, (ANIMTRACKERID)tr.nId, hAnim);
				tr.hAnim = hAnim;
				tr.bLoop = g_pModelLT->GetLooping(s.hBody, (ANIMTRACKERID)tr.nId) == LT_YES ? 1 : 0;
				tr.fRate = ctx.GetAnimRate();
			}
		}
		const uint32 nDims = s.apCtx[kLower]->IsEnabled() ? s.apCtx[kLower]->GetTrackerID() : MAIN_TRACKER;
		static Track s_aSent[kNumCtx];
		static uint32 s_nSentDims = 0xFFFFFFFF, s_nSentCtx = 0;
		static HOBJECT s_hSentFor = NULL;
		static int s_nEvery = -1;		// test switch FEAR_SPLIT_ANIMEVERY: every frame, as before the fix
		if (s_nEvery < 0)
		{
			char sz[8];
			s_nEvery = SplitTestEnv("FEAR_SPLIT_ANIMEVERY", sz, LTARRAYSIZE(sz)) ? 1 : 0;
		}
		const bool bChanged = s_nEvery || s_hSentFor != (HOBJECT)s.hServer || s_nSentCtx != s.nCtx ||
			s_nSentDims != nDims || memcmp(s_aSent, aNow, sizeof(aNow)) != 0;
		static uint32 s_nFrames = 0, s_nSends = 0;
		static double s_fCountAt = 0.0;
		++s_nFrames;
		if (bChanged)
			++s_nSends;
		const double fNow = RealTimeTimer::Instance().GetTimerAccumulatedS();
		if (fNow - s_fCountAt >= 5.0)
		{
			Log("seat2 animation updates sent %u of %u frames\n", s_nSends, s_nFrames);
			s_nFrames = s_nSends = 0;
			s_fCountAt = fNow;
		}
		cMsg.Writebool(bChanged);
		if (bChanged && s.bJumped && s_szLog[0])
		{
			// Test log: what changed, frame to frame, while in the air (player 1 saw the jump stutter).
			for (uint32 i = 0; i < s.nCtx; ++i)
			{
				const Track& a = s_aSent[i];
				const Track& b = aNow[i];
				if (memcmp(&a, &b, sizeof(Track)) == 0)
					continue;
				char szA[48] = "-", szB[48] = "-";
				if (a.hAnim != INVALID_MODEL_ANIM)
					g_pModelLT->GetAnimName(s.hBody, a.hAnim, szA, LTARRAYSIZE(szA));
				if (b.hAnim != INVALID_MODEL_ANIM)
					g_pModelLT->GetAnimName(s.hBody, b.hAnim, szB, LTARRAYSIZE(szB));
				Log("seat2 air-change ctx%u anim %s->%s set %u->%u on %u->%u loop %u->%u rate %.3f->%.3f\n", i, szA, szB,
					a.hSet, b.hSet, a.bEnabled, b.bEnabled, a.bLoop, b.bLoop, a.fRate, b.fRate);
			}
		}
		if (bChanged)
		{
			memcpy(s_aSent, aNow, sizeof(aNow));
			s_nSentDims = nDims;
			s_nSentCtx = s.nCtx;
			s_hSentFor = s.hServer;
			cMsg.Writebool(true);		// the player body format
			cMsg.Writeuint8((uint8)s.nCtx);
			for (uint32 i = 0; i < s.nCtx; ++i)
			{
				const Track& tr = aNow[i];
				cMsg.Writeuint8((uint8)tr.nId);
				if (tr.nId != MAIN_TRACKER)
					cMsg.Writeuint32(tr.hSet);
				cMsg.Writebool(tr.bEnabled != 0);
				if (tr.bEnabled)
				{
					cMsg.Writeuint32(tr.hAnim);
					cMsg.Writebool(false);		// no explicit time
					cMsg.Writebool(tr.bLoop != 0);
					cMsg.Writebool(true);
					cMsg.Writefloat(tr.fRate);
				}
			}
			cMsg.Writeuint8((uint8)nDims);
		}
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	// Test runs: one line each half second and at each change of the scripted phase.
	static void Trace(const char* pszPhase)
	{
		if (!s_szLog[0])
			return;
		static const char* s_pszLast = NULL;
		static DWORD s_nLast = 0;
		const DWORD nNow = GetTickCount();
		if (pszPhase == s_pszLast && nNow - s_nLast < 500)
			return;
		s_pszLast = pszPhase;
		s_nLast = nNow;

		Seat& s = s_Seat;
		LTVector vBody, vServer, vVel, vP1(0.0f, 0.0f, 0.0f);
		g_pLTClient->GetObjectPos(s.hBody, &vBody);
		g_pLTClient->GetObjectPos(s.hServer, &vServer);
		g_pPhysicsLT->GetVelocity(s.hBody, &vVel);
		float fYaw1 = 0.0f;
		if (HOBJECT hP1 = g_pMoveMgr->GetObject())
			g_pLTClient->GetObjectPos(hP1, &vP1);
		fYaw1 = Eul_FromQuat(g_pPlayerMgr->GetPlayerCamera()->GetCameraRotation(), EulOrdYXZr).x;
		HMODELANIM hLocal = INVALID_MODEL_ANIM, hRemote = INVALID_MODEL_ANIM;
		const ANIMTRACKERID nLower = s.apCtx[kLower]->GetTrackerID();
		g_pModelLT->GetCurAnim(s.hBody, nLower, hLocal);
		g_pModelLT->GetCurAnim(s.hServer, nLower, hRemote);
		char szAnim[128] = "-";
		if (hLocal != INVALID_MODEL_ANIM)
			g_pModelLT->GetAnimName(s.hBody, hLocal, szAnim, LTARRAYSIZE(szAnim));

		Log("seat2 t=%.2f phase=%s pos=%.1f,%.1f,%.1f srv=%.1f,%.1f,%.1f speed=%.0f yaw=%.3f pitch=%.3f "
			"ground=%d crouch=%d dimy=%.1f eye=%.1f p1=%.1f,%.1f,%.1f p1yaw=%.3f animsync=%d anim=%s\n",
			s.fAge, pszPhase, vBody.x, vBody.y, vBody.z, vServer.x, vServer.y, vServer.z,
			sqrtf(vVel.x * vVel.x + vVel.z * vVel.z), s.fYaw, s.fPitch, s.bOnGround ? 1 : 0,
			s.bCrouched ? 1 : 0, s.vDims.y, s.vEye.y, vP1.x, vP1.y, vP1.z, fYaw1,
			hLocal == hRemote ? 1 : 0, szAnim);

		float p1, h1, x1, p2, h2, x2;
		SplitPose::Measure(g_pLTClient->GetClientObject(), p1, h1, x1);
		SplitPose::Measure(s.hServer, p2, h2, x2);
		Log("pose t=%.2f phase=%s p1view=%.2f p1lean=%.3f p1model=%.2f,%.1f,%.1f "
			"p2view=%.2f p2lean=%.3f p2model=%.2f,%.1f,%.1f blocked=%d\n", s.fAge, pszPhase,
			Eul_FromQuat(g_pPlayerMgr->GetPlayerCamera()->GetCameraRotation(), EulOrdYXZr).y,
			g_pPlayerMgr->GetLeanMgr()->GetLeanAngle(), p1, h1, x1,
			s.fPitch, SplitPose::s_fAngle, p2, h2, x2, SplitPose::s_bBlocked ? 1 : 0);
	}

	void Update()
	{
		Init();
		if (IsMultiplayerGameClient())
			return;

		Seat& s = s_Seat;
		if (!IsActive())
		{
			if (s.hBody)
				DestroyBody();		// the server object went away
			if (s_vtEnable.GetFloat() != 0.0f && s_vtSeats.GetFloat() >= 2.0f && g_pPlayerMgr->IsPlayerAlive())
			{
				const DWORD nNow = GetTickCount();
				if (nNow - s_nLastWant > 1000)
				{
					s_nLastWant = nNow;
					CAutoMessage cMsg;
					cMsg.Writeuint8(MID_SPLITSCREEN);
					cMsg.Writeuint8(kSplitMsg_Want);
					g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
				}
			}
			return;
		}
		if (!s.bHaveCode || g_pGameClientShell->IsServerPaused())
			return;

		float dt = ObjectContextTimer(s.hServer).GetTimerElapsedS();
		if (dt > 0.1f)
			dt = 0.1f;

		SplitPad::State pad;
		const char* pszPhase;
		ReadPad(pad, pszPhase);
		const int nLean = SplitPad::Lean(pad, s.lean);

		// A ride (the intro helicopter) or scene happens to player 1. Player 2 watches it full
		// screen and is put next to player 1 when it ends: one owner of the story.
		const float dtWall = LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1f);
		s.fNoControlTime = g_pPlayerMgr->IsPlayerMovementAllowed() ? 0.0f : s.fNoControlTime + dtWall;
		const bool bRiding = g_pMoveMgr->GetVehicleMgr()->IsVehiclePhysics() || (s.fNoControlTime > 0.5f && !s.bP1Downed);
		if (bRiding)
		{
			s.fRideTime += dtWall;
		}
		else if (s.bRiding)
		{
			Log("seat2 ride over after %.1fs\n", s.fRideTime);
			s.fRideTime = 0.0f;
			SendRegroup();
		}
		if (bRiding != s.bRiding)
		{
			s.bRiding = bRiding;
			ShowOwnModel(!bRiding);
			if (bRiding)
				Log("seat2 ride start\n");
		}
		const bool bAllowed = !bRiding && (g_pPlayerMgr->IsPlayerMovementAllowed() || s.bP1Downed);
		if (bAllowed && !s.bAnimCam)		// (an animation driving the camera has the view, as for player 1)
		{
			// Squared response: fine aim near the centre, fast turns at the edge. Not slowed by slow-mo.
			const float dtReal = LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1f);
			s.fYaw += pad.fLookX * fabsf(pad.fLookX) * kYawSpeed * dtReal;
			if (s.fYaw > MATH_PI) s.fYaw -= MATH_TWOPI;
			if (s.fYaw < -MATH_PI) s.fYaw += MATH_TWOPI;
			s.fPitch -= pad.fLookY * fabsf(pad.fLookY) * kPitchSpeed * dtReal;
			s.fPitch = LTCLAMP(s.fPitch, -kMaxPitch, kMaxPitch);

		}
		// Down: player 2 can look around, nothing else. Player 1 revives them (UpdateRevive).
		const bool bActive = bAllowed && !s.bDowned;
		UpdateRevive(dtWall);
		// Player 2 holds X beside a downed player 1: the revive, not a reload or Use.
		const bool bReviving = UpdateReviveP1(dtWall, bActive && ((pad.nButtons & SplitPad::kX) || s_bTestP2Use));
		if (bReviving)
			pad.nPressed &= ~SplitPad::kX;
		// D-pad down: a medkit, as for player 1.
		if (bActive && (pad.nPressed & SplitPad::kDown) && s.nMedkits > 0)
		{
			HGEAR hMedkit = g_pWeaponDB->GetGearRecord("MedKit");
			if (hMedkit)
			{
				CAutoMessage cMsg;
				cMsg.Writeuint8(MID_SPLITSCREEN);
				cMsg.Writeuint8(kSplitMsg_Gear);
				cMsg.WriteDatabaseRecord(g_pLTDatabase, hMedkit);
				g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
				Log("seat2 medkit hp=%.1f medkits=%d\n", s.fHealth, (int)s.nMedkits);
			}
		}
		// D-pad up: the flashlight, as player 1's.
		if (bActive && (pad.nPressed & SplitPad::kUp))
			SplitFlash::Toggle();
		// RB: slow-mo on player 2's own meter, or off again if it is theirs (as player 1's RB).
		if (bActive && (pad.nPressed & SplitPad::kRB) && GameModeMgr::Instance().m_grbUseSlowMo)
		{
			SplitHUD::SlowMoPressed();
			CAutoMessage cMsg;
			cMsg.Writeuint8(MID_SPLITSCREEN);
			cMsg.Writeuint8(kSplitMsg_SlowMo);
			g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
			Log("seat2 slowmo pressed charge=%.2f/%.2f in=%d mine=%d p1charge=%.2f\n", s.fSlowMo, s.fSlowMoMax,
				g_pPlayerMgr->IsInSlowMo() ? 1 : 0, s.bSlowMoMine ? 1 : 0, (float)g_pPlayerMgr->GetSlowMoCurCharge());
		}
		// Back: a tap is the next grenade, as for player 1; held, it brings player 2 to player 1.
		if (bActive && (pad.nButtons & SplitPad::kBack))
		{
			const float fWas = s.fBackHeld;
			s.fBackHeld += LTMIN(RealTimeTimer::Instance().GetTimerElapsedS(), 0.1f);
			if (fWas < kRegroupHold && s.fBackHeld >= kRegroupHold)
				SendRegroup();
		}
		else
		{
			if (s.fBackHeld > 0.0f && s.fBackHeld < kRegroupHold && bActive)
				SplitGun::NextGrenade();
			s.fBackHeld = 0.0f;
		}

		// The two players don't block each other: co-op in FEAR's corridors would jam constantly.
		// Both local bodies are FLAG2_SPECIALNONSOLID, and the server object is client-nonsolid.
		g_pCommonLT->SetObjectFlags(s.hServer, OFT_Flags, FLAG_CLIENTNONSOLID, FLAG_CLIENTNONSOLID);

		g_pLTClient->SetObjectRotation(s.hBody, LTRotation(0.0f, s.fYaw, 0.0f));
		// The same option player 1 has: hold to crouch, or press to toggle (jump stands up).
		CUserProfile* pProfile = g_pProfileMgr ? g_pProfileMgr->GetCurrentProfile() : NULL;
		const bool bToggle = pProfile && pProfile->m_bCrouchToggle;
		if (!bToggle)
			s.bDuckLock = false;
		else if (bActive && (pad.nPressed & SplitPad::kB))
			s.bDuckLock = !s.bDuckLock;
		if (bActive && s.bDuckLock && (pad.nPressed & SplitPad::kA))
		{
			s.bDuckLock = false;
			pad.nPressed &= ~SplitPad::kA;
		}
		const bool bWantCrouch = bActive &&
			(s.bDuckLock || (!bToggle && (pad.nButtons & SplitPad::kB) != 0));
		s.bCrouched = bWantCrouch || s.bDowned || (s.bCrouched && !CanStand());

		if (s.bRiding)
		{
			// Wait where the ride began: simulating would drop player 2 out of the helicopter.
			g_pPhysicsLT->SetVelocity(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
			g_pPhysicsLT->SetAcceleration(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
		}
		else if (dt > 0.0f)
		{
			if (SplitLadder::IsClimbing())
			{
				SplitLadder::Climb(pad, dt, bActive);
				pad.nPressed &= ~(SplitPad::kA | SplitPad::kX);	// they were the let-go
			}
			else
			{
				UpdateGround();
				Move(pad, dt, bActive);
			}
		}
		if (s.bRiding && SplitLadder::IsClimbing())
			SplitLadder::Reset();
		const bool bClimbing = SplitLadder::IsClimbing();
		// X is Use when there's something to use, reload otherwise (player 1's X is both). A ladder in
		// reach comes first, as for player 1.
		if (bActive && !bClimbing && (pad.nPressed & SplitPad::kX) && (SplitLadder::TryMount() || TryUse()))
			pad.nPressed &= ~SplitPad::kX;
		SplitGun::Control(pad, bActive && !SplitLadder::IsClimbing(), s.bJumped, dt);
		Animate(pad, bActive && !SplitLadder::IsClimbing());
		SplitPose::AimBody(s.hBody, s.vEye, s.fPitch, s.fYaw, s.bRiding);
		LTVector vVelNow;
		g_pPhysicsLT->GetVelocity(s.hBody, &vVelNow);
		SplitPose::Update(s.hBody, s.hServer, s.fYaw, bActive && s.bOnGround ? nLean : 0,
			sqrtf(vVelNow.x * vVelNow.x + vVelNow.z * vVelNow.z), dt);
		UpdateEye();
		UpdateAnimCamera();
		SplitGun::Motion motion;
		const float fPush = bActive ? sqrtf(pad.fMoveX * pad.fMoveX + pad.fMoveY * pad.fMoveY) : 0.0f;
		motion.bMoving = fPush > 0.01f;
		motion.bRun = fPush >= 0.7f && !s.bCrouched && !SplitGun::IsAiming();
		motion.bCrouch = s.bCrouched;
		motion.bAir = !s.bOnGround;
		SplitGun::Finish(s.vEye, s.fPitch, s.fYaw, motion, dt);
		s.fPitch = LTCLAMP(s.fPitch, -kMaxPitch, kMaxPitch);
		SplitPose::DriveModels(s.hServer, s.vEye, s.fPitch, s.fYaw, s.bRiding);
		SplitFlash::Update(LTRigidTransform(s.vEye, LTRotation(s.fPitch, s.fYaw, SplitPose::CameraRoll())),
			bActive && !s.bRiding, dt);

		SendMove();
		UpdateHUD();
		Trace(pszPhase);
		if (!s.bRiding)
			s.fAge += dt;		// the bot timeline waits for rides to end
	}

	bool GetView(LTRigidTransform& tView)
	{
		if (!IsActive())
			return false;
		tView.m_vPos = s_Seat.vEye;
		tView.m_rRot = s_Seat.bAnimCam ? s_Seat.rView : LTRotation(s_Seat.fPitch, s_Seat.fYaw, SplitPose::CameraRoll());
		return true;
	}

	// Player 1 sees their own leg in a jump kick: their first-person body is the same headless model
	// (the head is an attachment). Player 2's local body plays the kick, so it is shown in their view
	// for that time; it is never visible otherwise (player 1 sees the server model).
	void ShowOwnBody(bool bShow)
	{
		if (!s_Seat.hBody)
			return;
		static int s_nAlways = -1;		// test switch FEAR_SPLIT_SHOWBODY: shown all the time
		if (s_nAlways < 0)
		{
			char sz[8];
			s_nAlways = SplitTestEnv("FEAR_SPLIT_SHOWBODY", sz, LTARRAYSIZE(sz)) ? 1 : 0;
		}
		const bool bOn = bShow && !s_Seat.bRiding && (SplitGun::IsKicking() || s_nAlways);
		g_pCommonLT->SetObjectFlags(s_Seat.hBody, OFT_Flags, bOn ? FLAG_VISIBLE : 0, FLAG_VISIBLE);
	}

	// With everything attached to it, and only what was showing comes back (not a hidden second pistol).
	void ShowOwnModel(bool bShow)
	{
		static LTObjRef s_aHid[40];
		static uint32 s_nHid = 0;
		if (bShow)
		{
			for (uint32 i = 0; i < s_nHid; ++i)
			{
				if (s_aHid[i])
					g_pCommonLT->SetObjectFlags(s_aHid[i], OFT_Flags, FLAG_VISIBLE, FLAG_VISIBLE);
				s_aHid[i] = NULL;
			}
			s_nHid = 0;
		}
		if (!s_Seat.hServer)
			return;
		g_pCommonLT->SetObjectFlags(s_Seat.hServer, OFT_Flags, bShow ? FLAG_VISIBLE : 0, FLAG_VISIBLE);
		if (bShow)
			return;
		HLOCALOBJ aList[20];
		uint32 nWritten = 0, nTotal = 0;
		g_pCommonLT->GetAttachments(s_Seat.hServer, aList, 20, nWritten, nTotal);
		for (uint32 i = 0; i < nWritten && i < 20 && s_nHid < LTARRAYSIZE(s_aHid); ++i)
		{
			uint32 nFlags = 0;
			g_pCommonLT->GetObjectFlags(aList[i], OFT_Flags, nFlags);
			if (!(nFlags & FLAG_VISIBLE))
				continue;
			g_pCommonLT->SetObjectFlags(aList[i], OFT_Flags, 0, FLAG_VISIBLE);
			s_aHid[s_nHid++] = aList[i];
		}
	}

	void ShowViewModel(bool bShow)
	{
		// Down, or on a ladder (player 1's gun is put away there too): no hands or gun in view.
		SplitGun::ShowView(bShow && !s_Seat.bDowned && !SplitLadder::IsClimbing());
	}

	bool GetCrosshair(float& fSpread)
	{
		return IsActive() && !s_Seat.bDowned && SplitGun::Crosshair(fSpread);
	}

	float ViewZoom()
	{
		return SplitGun::Zoom();
	}

	bool OnModelKey(HOBJECT hObj, ANIMTRACKERID nTracker, ArgList* pArgs)
	{
		return SplitGun::OnModelKey(hObj, nTracker, pArgs);
	}

	uint32 AddPushObjects(HOBJECT* pList, uint32 nCount)
	{
		if (IsActive())
		{
			pList[nCount++] = s_Seat.hBody;
		}
		return nCount;
	}
}
