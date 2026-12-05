// Player 2's weapons, client half. Included by SplitSeatClient.inl.
//
// CClientWeapon can't be reused: it's wired to player 1's body, stats, camera and HUD. This follows
// the same design. The body's own animations time everything (their FIRE_KEY frames are the shots),
// the server resolves each shot, and player 2's view shows the body with the gun in its hands.
#include "ClientUtilities.h"
#include "WeaponFXTypes.h"
#include "AnimationPropStrings.h"
#include "FXDB.h"

namespace SplitGun
{
	enum { kRight, kLeft, kHands };
	const float kAimTime = 0.15f;
	const int kMaxGrenades = 16;

	struct Gun
	{
		HWEAPON hWeapon;
		HAMMO hAmmo;
		HWEAPONDATA hData;
		EnumAnimProp eWeapon;
		EnumAnimProp eAction;		// playing on the upper body, or kAP_None
		EnumAnimProp eHand;
		LTObjRef aModel[kHands];
		HMODELSOCKET aSocket[kHands];
		HMODELANIM hLastAnim;
		HMOD hScope;
		int32 nClip, nTotal;
		int nPendingShots;
		bool bDual, bSemi, bLoop, bPendingLeft;
		bool bWantReload, bWantNext, bAiming, bTriggerWas, bAimWas;
		uint8 nGuns, nPerturbCount;
		float fRecoil, fSinceShot, fPerturb, fZoom;
		LTVector vLastForward;

		// Grenades and melee: the actions CPlayerBodyMgr plays from the body, not the gun.
		bool bBodyAction;		// eAction is one of those
		bool bFreshAction;		// begun this frame: Animate may lock the full body
		bool bMainLocked;		// playing as a full-body animation
		int nGrenade;			// index into the player grenade list
		int nPendingThrows, nPendingMelee;
		HAMMO hMeleeAmmo;
		char szMeleeNode[32];
	};

	static Gun s;
	static HOBJECT s_hBody;
	static CAnimationContext* s_pUpper;
	static CAnimationContext* s_pMain;
	static int16 s_anGrenades[kMaxGrenades];	// what the server says player 2 carries
	static uint8 s_nGrenadeTypes;
	static char s_szLog[MAX_PATH];
	static int s_nShots;

	// What the server last said.
	static HWEAPON s_hSrvWeapon;
	static HAMMO s_hSrvAmmo;
	static int32 s_nSrvClip, s_nSrvTotal;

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

	static void RemoveModels()
	{
		for (int i = 0; i < kHands; ++i)
		{
			if (s.aModel[i])
				g_pLTClient->RemoveObject(s.aModel[i]);
			s.aModel[i] = NULL;
			s.aSocket[i] = INVALID_MODEL_SOCKET;
		}
	}

	static void Reset()
	{
		RemoveModels();
		s.hWeapon = NULL;
		s.hAmmo = NULL;
		s.hData = NULL;
		s.hScope = NULL;
		s.eWeapon = s.eAction = s.eHand = kAP_None;
		s.hLastAnim = INVALID_MODEL_ANIM;
		s.nClip = s.nTotal = s.nPendingShots = 0;
		s.bDual = s.bSemi = s.bLoop = s.bPendingLeft = false;
		s.bWantReload = s.bWantNext = s.bAiming = s.bTriggerWas = s.bAimWas = false;
		s.nGuns = s.nPerturbCount = 0;
		s.fRecoil = s.fSinceShot = s.fPerturb = s.fZoom = 0.0f;
		s.vLastForward.Init(0.0f, 0.0f, 1.0f);
		s.bBodyAction = s.bFreshAction = s.bMainLocked = false;
		s.nGrenade = 0;
		s.nPendingThrows = s.nPendingMelee = 0;
		s.hMeleeAmmo = NULL;
		s.szMeleeNode[0] = 0;
		s_hSrvWeapon = NULL;
		s_hSrvAmmo = NULL;
		memset(s_anGrenades, 0, sizeof(s_anGrenades));
		s_nGrenadeTypes = 0;
	}

	static void Create(HOBJECT hBody, CAnimationContext* pUpper, CAnimationContext* pMain)
	{
		if (!SplitTestEnv("FEAR_SPLIT_LOG", s_szLog, MAX_PATH))
			s_szLog[0] = 0;
		Reset();
		s_hBody = hBody;
		s_pUpper = pUpper;
		s_pMain = pMain;
		g_pCommonLT->SetObjectFlags(hBody, OFT_Client, CF_NOTIFYMODELKEYS, CF_NOTIFYMODELKEYS);
		g_pLTClient->SetObjectShadowLOD(hBody, eEngineLOD_Never);	// the world model casts the shadow
	}

	static void Destroy()
	{
		Reset();
		s_hBody = NULL;
		s_pUpper = NULL;
		s_pMain = NULL;
	}

	static void ReadState(ILTMessage_Read* pMsg)
	{
		s_hSrvWeapon = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetWeaponsCategory());
		s_hSrvAmmo = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetAmmoCategory());
		s_nSrvClip = pMsg->Readint32();
		s_nSrvTotal = pMsg->Readint32();
		s.nGuns = pMsg->Readuint8();
		const uint8 nTypes = pMsg->Readuint8();
		s_nGrenadeTypes = (uint8)LTMIN(nTypes, (uint8)kMaxGrenades);
		for (uint8 i = 0; i < nTypes; ++i)
		{
			const int16 n = pMsg->Readint16();
			if (i < kMaxGrenades)
				s_anGrenades[i] = n;
		}
	}

	static HWEAPON Grenade()
	{
		return s.nGrenade < s_nGrenadeTypes ? g_pWeaponDB->GetPlayerGrenade((uint8)s.nGrenade) : NULL;
	}

	static int GrenadeCount()
	{
		return s.nGrenade < s_nGrenadeTypes ? s_anGrenades[s.nGrenade] : 0;
	}

	// Tap Back, as player 1's Back: the next kind player 2 has any of.
	static void NextGrenade()
	{
		for (int i = 1; i <= s_nGrenadeTypes; ++i)
		{
			const int n = (s.nGrenade + i) % LTMAX((int)s_nGrenadeTypes, 1);
			if (s_anGrenades[n] > 0)
			{
				if (n != s.nGrenade)
					Log("grenade select %s count=%d\n", g_pWeaponDB->GetRecordName(g_pWeaponDB->GetPlayerGrenade((uint8)n)),
						(int)s_anGrenades[n]);
				s.nGrenade = n;
				return;
			}
		}
	}

	static bool IsBodyActionProp(EnumAnimProp e)
	{
		return e == kAP_ACT_ThrowStart || e == kAP_ACT_ThrowHold || e == kAP_ACT_Throw ||
			e == kAP_ACT_FireSecondary || e == kAP_ACT_JumpIdleKick || e == kAP_ACT_JumpRunKick;
	}

	static bool IsKick(EnumAnimProp e)
	{
		return e == kAP_ACT_JumpIdleKick || e == kAP_ACT_JumpRunKick;
	}

	// A kick playing on the whole body (player 2 then sees their own leg, as player 1 does).
	static bool IsKicking()
	{
		return IsKick(s.eAction) && s.bBodyAction;
	}

	static bool IsGun()
	{
		return s.hWeapon && s.nGuns && s.hWeapon != g_pWeaponDB->GetUnarmedRecord();
	}

	static bool InfiniteClip()
	{
		return g_pWeaponDB->GetBool(s.hData, WDB_WEAPON_bInfiniteClip);
	}

	static int32 ClipSize()
	{
		return g_pWeaponDB->GetInt32(s.hData, WDB_WEAPON_nShotsPerClip);
	}

	static void CreateModel(int nHand, const char* pszStruct, const char* pszSocket)
	{
		HATTRIBUTE hStruct = g_pWeaponDB->GetAttribute(s.hData, pszStruct);
		if (!hStruct)
			return;
		HATTRIBUTE hAttr = g_pWeaponDB->GetStructAttribute(hStruct, 0, WDB_WEAPON_sHHModel);
		const char* pszFile = hAttr ? g_pWeaponDB->GetString(hAttr) : NULL;
		if (!pszFile || !pszFile[0])
			return;
		if (g_pModelLT->GetSocket(s_hBody, pszSocket, s.aSocket[nHand]) != LT_OK)
			return;

		ObjectCreateStruct ocs;
		ocs.m_ObjectType = OT_MODEL;
		ocs.SetFileName(pszFile);
		char szMaterials[256];
		LTSNPrintF(szMaterials, LTARRAYSIZE(szMaterials), "%s.0.%s",
			g_pLTDatabase->GetAttributeName(hStruct), WDB_WEAPON_sHHMaterial);
		g_pWeaponDB->CopyStringValues(s.hData, szMaterials, ocs.m_Materials[0],
			LTARRAYSIZE(ocs.m_Materials), LTARRAYSIZE(ocs.m_Materials[0]));
		HOBJECT hModel = g_pLTClient->CreateObject(&ocs);
		if (!hModel)
			return;
		ObjectContextTimer(s_hBody).ApplyTimerToObject(hModel);
		g_pCommonLT->SetObjectFlags(hModel, OFT_Client, CF_NOTIFYMODELKEYS, CF_NOTIFYMODELKEYS);
		g_pCommonLT->SetObjectFlags(hModel, OFT_Flags, 0, FLAG_VISIBLE);
		g_pLTClient->SetObjectShadowLOD(hModel, eEngineLOD_Never);
		g_pModelLT->SetLooping(hModel, MAIN_TRACKER, false);
		hAttr = g_pWeaponDB->GetStructAttribute(hStruct, 0, WDB_WEAPON_fHHScale);
		g_pLTClient->SetObjectScale(hModel, g_pWeaponDB->GetFloat(hAttr));
		s.aModel[nHand] = hModel;
	}

	static bool Playing()
	{
		return s.eAction != kAP_None &&
			(s_pUpper->IsLocked() || (s.bMainLocked && s_pMain && s_pMain->IsLocked()));
	}

	static void Begin(EnumAnimProp eAction)
	{
		if (s.eAction != kAP_None && s_pUpper->IsLocked())
			s_pUpper->ClearLock();
		if (s.bMainLocked && s_pMain && s_pMain->IsLocked())
			s_pMain->ClearLock();
		s.bMainLocked = false;
		s.bBodyAction = IsBodyActionProp(eAction);
		s.bFreshAction = s.bBodyAction;
		if (s.bBodyAction)
			Log("body action %s grenades=%d\n", AnimPropUtils::String(eAction), GrenadeCount());
		s.eAction = eAction;
		s_pUpper->Lock();
		const bool bLoop = eAction == kAP_ACT_Fire && !s.bSemi && !s.bDual && !s.bLoop;
		s_pUpper->LoopThroughFrame(bLoop);
		if (eAction == kAP_ACT_Fire && s.bDual)
			s.eHand = s.eHand == kAP_WHAND_Right ? kAP_WHAND_Left : kAP_WHAND_Right;
	}

	// The weapon in the server's hands becomes the one in ours.
	static void FollowServer()
	{
		if (!s_hSrvWeapon || s_hSrvWeapon == s.hWeapon)
		{
			if (s.hWeapon)
				s.nTotal = s_nSrvTotal;
			return;
		}
		RemoveModels();
		s.hWeapon = s_hSrvWeapon;
		s.hAmmo = s_hSrvAmmo;
		s.hData = g_pWeaponDB->GetWeaponData(s.hWeapon, !USE_AI_DATA);
		s.nClip = s_nSrvClip;
		s.nTotal = s_nSrvTotal;
		s.nPendingShots = 0;
		s.bWantReload = s.bWantNext = s.bAiming = false;
		s.bDual = !!g_pWeaponDB->GetRecordLink(s.hData, WDB_WEAPON_rSingleWeapon);
		s.bSemi = g_pWeaponDB->GetBool(s.hData, WDB_WEAPON_bSemiAuto);
		s.bLoop = g_pWeaponDB->GetBool(s.hData, WDB_WEAPON_bLoopPrePostFire);
		s.eHand = s.bDual ? kAP_WHAND_Right : kAP_None;
		s.hLastAnim = INVALID_MODEL_ANIM;

		s.eWeapon = AnimPropUtils::Enum(g_pWeaponDB->GetString(s.hData, WDB_WEAPON_sAnimationProperty));
		if (s.eWeapon >= AnimPropUtils::Count())
			s.eWeapon = kAP_None;

		s.hScope = NULL;
		const uint32 nMods = g_pWeaponDB->GetNumValues(s.hData, WDB_WEAPON_rModName);
		for (uint32 i = 0; i < nMods; ++i)
		{
			HMOD hMod = g_pWeaponDB->GetRecordLink(s.hData, WDB_WEAPON_rModName, i);
			if (hMod && g_pWeaponDB->GetModType(hMod) == SCOPE)
				s.hScope = hMod;
		}

		CreateModel(kRight, WDB_WEAPON_RightHandWeapon, "RightHand");
		CreateModel(kLeft, WDB_WEAPON_LeftHandWeapon, "LeftHand");
		Begin(kAP_ACT_Select);
		Log("gun select %s clip=%d total=%d guns=%d models=%d%d\n", g_pWeaponDB->GetRecordName(s.hWeapon),
			s.nClip, s.nTotal, (int)s.nGuns, s.aModel[kRight] ? 1 : 0, s.aModel[kLeft] ? 1 : 0);
	}

	// Player 2's weapon numbers for their HUD.
	static void HudFill(SplitStats& st)
	{
		st.hWeapon = IsGun() ? s.hWeapon : NULL;
		st.hAmmo = IsGun() ? s.hAmmo : NULL;
		st.nAmmoTotal = (uint32)LTMAX(s.nTotal, 0);
		st.nClip = InfiniteClip() ? 0 : s.nClip;
		st.bWeaponReady = s.eAction != kAP_ACT_Select && s.eAction != kAP_ACT_Deselect;
		st.hGrenade = Grenade();
		st.hGrenadeAmmo = st.hGrenade ? g_pWeaponDB->GetRecordLink(
			g_pWeaponDB->GetWeaponData(st.hGrenade, !USE_AI_DATA), WDB_WEAPON_rAmmoName) : NULL;
		st.nGrenades = (uint32)LTMAX(GrenadeCount(), 0);
	}

	// Going down: whatever the hands were doing ends now, and no shot or throw still due goes out.
	static void Stop()
	{
		if (s.eAction != kAP_None && s_pUpper && s_pUpper->IsLocked())
			s_pUpper->ClearLock();
		if (s.bMainLocked && s_pMain && s_pMain->IsLocked())
			s_pMain->ClearLock();
		s.eAction = kAP_None;
		s.bBodyAction = s.bFreshAction = s.bMainLocked = false;
		s.nPendingShots = s.nPendingThrows = s.nPendingMelee = 0;
		s.bWantReload = s.bWantNext = s.bAiming = false;
	}

	static void SendSimple(uint8 nMsg)
	{
		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(nMsg);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	static void FinishReload()
	{
		s.nClip = LTMIN(s.nTotal, ClipSize());
		Log("gun reloaded clip=%d total=%d\n", s.nClip, s.nTotal);
	}

	// Before Animate: decides what the upper body plays.
	static void Control(const SplitPad::State& pad, bool bAllowed, bool bClimbOrAir, float dt)
	{
		if (!s_pUpper)
			return;
		FollowServer();
		if (!s.hWeapon)
			return;

		const bool bTrigger = bAllowed && pad.bFire;
		const bool bPulled = bTrigger && !s.bTriggerWas;
		const bool bAimPressed = bAllowed && pad.bAim && !s.bAimWas;
		s.bTriggerWas = bTrigger;
		s.bAimWas = bAllowed && pad.bAim;

		const bool bGun = IsGun();
		// Y: a tap is the next weapon (on release), held half a second it drops the gun in hand (owner's
		// choice, 2026-11-27; player 1's Y does the same, SplitP1.inl).
		static DWORD s_nYDownAt;
		static bool s_bYDown, s_bYDropped;
		const DWORD nNow = GetTickCount();
		const bool bY = bAllowed && (pad.nButtons & SplitPad::kY) != 0;
		bool bYTap = false;
		if (bY && !s_bYDown)
		{
			s_nYDownAt = nNow;
			s_bYDropped = false;
		}
		else if (bY && !s_bYDropped && nNow - s_nYDownAt >= 500)
		{
			s_bYDropped = true;
			if (bGun && (s.eAction == kAP_None || !Playing()))
			{
				SendSimple(kSplitMsg_DropWeapon);
				Log("gun drop asked\n");
			}
		}
		else if (!bY && s_bYDown && !s_bYDropped)
			bYTap = true;
		s_bYDown = bY;
		if (bGun && bAllowed)
		{
			if ((pad.nPressed & SplitPad::kX) && !InfiniteClip() && s.nClip < LTMIN(s.nTotal, ClipSize()))
				s.bWantReload = true;
			if (bYTap && s.nGuns > 1)
				s.bWantNext = true;
			if (bAimPressed)
				s.bAiming = !s.bAiming && s.hScope;		// a toggle, as for player 1
		}
		if (!bGun || !bAllowed || bClimbOrAir || s.bWantReload || s.bWantNext ||
			(s.eAction != kAP_None && s.bBodyAction))
		{
			s.bAiming = false;
		}

		const bool bHaveShot = bGun && (InfiniteClip() ? s.nTotal > 0 : s.nClip > 0);
		if (bGun && !bHaveShot && !InfiniteClip() && s.nTotal > 0 && ClipSize() > 0)
			s.bWantReload = true;		// empty: reload by itself, as stock does

		// LB throws (held, it waits to throw), R3 hits with the gun, or kicks in the air.
		if (GrenadeCount() <= 0)
			NextGrenade();
		const bool bThrowHeld = bAllowed && (pad.nButtons & SplitPad::kLB) != 0;
		const bool bThrow = bAllowed && (pad.nPressed & SplitPad::kLB) && Grenade() && GrenadeCount() > 0;
		const bool bMelee = bAllowed && (pad.nPressed & SplitPad::kRThumb) != 0;
		const bool bPlaying = Playing();
		const bool bCanCut = !bPlaying || s.eAction == kAP_ACT_Fire || s.eAction == kAP_ACT_PreFire ||
			s.eAction == kAP_ACT_PostFire;
		if (bCanCut && (bThrow || bMelee))
		{
			if (bThrow)
				Begin(kAP_ACT_ThrowStart);
			else if (bClimbOrAir)
				Begin(pad.fMoveY > 0.3f ? kAP_ACT_JumpRunKick : kAP_ACT_JumpIdleKick);
			else
				Begin(kAP_ACT_FireSecondary);
			s.bAiming = false;
			return;
		}

		if (bPlaying)
		{
			if (s.eAction == kAP_ACT_ThrowHold && !bThrowHeld)
			{
				Begin(kAP_ACT_Throw);
				return;
			}
			// Letting go ends automatic fire at the end of the animation.
			if (s.eAction == kAP_ACT_Fire && !(bTrigger && bHaveShot))
				s_pUpper->LoopThroughFrame(false);
			if (s.eAction == kAP_ACT_Reload && s.bWantNext)
			{
				s_pUpper->ClearLock();
				Begin(kAP_ACT_Deselect);
			}
			return;
		}

		const EnumAnimProp eDone = s.eAction;
		s.eAction = kAP_None;
		const bool bPre = bGun && g_pWeaponDB->GetBool(s.hData, WDB_WEAPON_bUsePreFire);
		const bool bPost = bGun && g_pWeaponDB->GetBool(s.hData, WDB_WEAPON_bUsePostFire);
		const bool bAgain = bTrigger && bHaveShot && !s.bWantReload && !s.bWantNext;

		s.bBodyAction = s.bMainLocked = false;
		switch (eDone)
		{
		case kAP_ACT_ThrowStart:
		case kAP_ACT_ThrowHold:
			Begin(bThrowHeld ? kAP_ACT_ThrowHold : kAP_ACT_Throw);
			return;
		case kAP_ACT_PreFire:
			Begin(kAP_ACT_Fire);
			return;
		case kAP_ACT_Fire:
			if (bPost && (s.bLoop || !bAgain))
			{
				Begin(kAP_ACT_PostFire);
				return;
			}
			break;
		case kAP_ACT_Reload:
			FinishReload();
			s.bWantReload = false;
			return;
		case kAP_ACT_Deselect:
			SendSimple(kSplitMsg_NextWeapon);
			s.bWantNext = false;
			return;
		}

		if (s.bWantNext)
			Begin(kAP_ACT_Deselect);
		else if (s.bWantReload)
		{
			SendSimple(kSplitMsg_Reload);
			Begin(kAP_ACT_Reload);
			Log("gun reload clip=%d total=%d\n", s.nClip, s.nTotal);
		}
		else if (bAgain || (bPulled && bHaveShot))
			Begin(bPre && eDone != kAP_ACT_Fire ? kAP_ACT_PreFire : kAP_ACT_Fire);
	}

	static EnumAnimProp WeaponProp()
	{
		return s.eWeapon;
	}

	static bool IsAiming()
	{
		return s.bAiming;
	}

	// The action is the upper body's alone: the legs keep walking.
	static void AddUpperProps(CAnimationProps& props)
	{
		if (s.eAction != kAP_None)
			props.Set(kAPG_Action, s.eAction);
		if (s.eHand != kAP_None)
			props.Set(kAPG_WeaponHand, s.eHand);
	}

	// Grenades and melee go to every context, as CPlayerBodyMgr::SetAnimProp does: a full-body
	// animation plays if there is one (kicks), otherwise the upper body's alone.
	static void AddBodyProps(CAnimationProps& props)
	{
		if (s.bAiming)
			props.Set(kAPG_WeaponPosition, kAP_WPOS_Up);
		if (s.eAction != kAP_None && s.bBodyAction)
		{
			props.Set(kAPG_Action, s.eAction);
			if (IsKick(s.eAction))
				props.Set(kAPG_Movement, kAP_None);
		}
	}

	// Animate, when the full-body context has an animation for the props.
	static void OnFullBody(CAnimationContext* pLower)
	{
		if (!s.bFreshAction || !s_pMain)
			return;
		s.bFreshAction = false;
		s_pMain->Lock();
		pLower->Lock();
		s.bMainLocked = true;
		Log("body action %s full body\n", AnimPropUtils::String(s.eAction));
	}

	static bool UpperFollowsFullBody()
	{
		return s.eAction == kAP_None || s.bMainLocked;
	}

	static void AfterAnimate()
	{
		s.bFreshAction = false;
	}

	static bool IsOurModel(HOBJECT hObj)
	{
		return hObj && (hObj == s.aModel[kRight] || hObj == s.aModel[kLeft]);
	}

	static bool OnModelKey(HOBJECT hObj, ANIMTRACKERID nTracker, ArgList* pArgs)
	{
		if (!hObj || !s_hBody || (hObj != s_hBody && !IsOurModel(hObj)))
			return false;
		if (!pArgs || !pArgs->argv || !pArgs->argc || !pArgs->argv[0])
			return true;
		// The lower body repeats full-body animations' keys.
		if (hObj == s_hBody && nTracker != s_pUpper->GetTrackerID())
			return true;

		const char* pszKey = pArgs->argv[0];
		if (hObj == s_hBody && s.bBodyAction && s.eAction != kAP_None)
		{
			Log("body key %s %s %s during %s\n", pszKey, pArgs->argc > 1 ? pArgs->argv[1] : "",
				pArgs->argc > 2 ? pArgs->argv[2] : "", AnimPropUtils::String(s.eAction));
			// CPlayerBodyMgr::OnModelKey: THROW lets the grenade go, FIRE [ammo] [node] is the blow.
			if (LTStrIEquals(pszKey, "THROW"))
			{
				++s.nPendingThrows;
				return true;
			}
			if (LTStrIEquals(pszKey, "FIRE"))
			{
				HAMMO hAmmo = NULL;
				if (pArgs->argc > 1 && pArgs->argv[1] && pArgs->argv[1][0])
					hAmmo = g_pWeaponDB->GetAmmoRecord(pArgs->argv[1]);
				else if (s.hData)
					hAmmo = g_pWeaponDB->GetRecordLink(s.hData, WDB_WEAPON_rDefaultMeleeAmmo);
				s.hMeleeAmmo = hAmmo;
				LTStrCpy(s.szMeleeNode, pArgs->argc > 2 && pArgs->argv[2] ? pArgs->argv[2] : "",
					LTARRAYSIZE(s.szMeleeNode));
				++s.nPendingMelee;
				return true;
			}
		}
		if (LTStrIEquals(pszKey, WEAPON_KEY_FIRE))
		{
			if (s.eAction == kAP_ACT_Fire || s.eAction == kAP_ACT_PreFire || s.eAction == kAP_ACT_PostFire)
			{
				++s.nPendingShots;
				s.bPendingLeft = pArgs->argc == 2 && pArgs->argv[1] && LTStrIEquals(pArgs->argv[1], "LEFT");
			}
		}
		else if (LTStrIEquals(pszKey, WEAPON_KEY_SOUND) && pArgs->argc > 1 && s.hWeapon)
		{
			const PlayerSoundId eSound = (PlayerSoundId)atoi(pArgs->argv[1]);
			if (eSound != PSI_FIRE && eSound != PSI_SILENCED_FIRE)	// the shot's effect plays those
				::PlayWeaponSound(s.hWeapon, !USE_AI_DATA, LTVector(0.0f, 0.0f, 0.0f), eSound, true);
		}
		return true;
	}

	struct Motion
	{
		bool bMoving, bRun, bCrouch, bAir;
	};

	// CAccuracyMgr's rules: the worst of movement, recoil and turning, eased.
	static void UpdateAccuracy(const Motion& m, const LTVector& vForward, float dt)
	{
		s.fSinceShot += dt;
		if (s.fSinceShot >= 0.03f && s.fRecoil > 0.0f)
		{
			const float fDecay = g_pWeaponDB->GetFloat(s.hData, WDB_WEAPON_fFireRecoilDecay);
			s.fRecoil = LTMAX(0.0f, s.fRecoil - fDecay * GetConsoleFloat("CamRecoilRecoverFactor", 0.75f) * dt);
		}
		const char* pszState;
		if (m.bAir)				pszState = WDB_WEAPON_fJump;
		else if (m.bRun)		pszState = WDB_WEAPON_fRun;
		else if (s.bAiming)		pszState = m.bCrouch ? (m.bMoving ? WDB_WEAPON_fAim_Crouch_Walk : WDB_WEAPON_fAim_Crouch)
													 : (m.bMoving ? WDB_WEAPON_fAim_Walk : WDB_WEAPON_fAim);
		else					pszState = m.bCrouch ? (m.bMoving ? WDB_WEAPON_fCrouch_Walk : WDB_WEAPON_fCrouch)
													 : (m.bMoving ? WDB_WEAPON_fWalk : WDB_WEAPON_fStand);
		float fWant = g_pWeaponDB->GetFloat(s.hData, pszState);

		const float fMax = LTMAX(GetConsoleFloat("CamRecoilMax", 5.0f), 0.01f);
		const float fKick = LTMIN(sqrtf(s.fRecoil / fMax), 1.0f) * g_pWeaponDB->GetFloat(s.hData, WDB_WEAPON_fRecoil);
		fWant = LTMAX(fWant, fKick);

		const float fTurn = LTCLAMP((1.0f - vForward.Dot(s.vLastForward)) / dt, 0.0f, 1.0f);
		fWant = LTMAX(fWant, LTMIN(g_pWeaponDB->GetFloat(s.hData, WDB_WEAPON_fTurn) * fTurn, 1.0f));
		s.vLastForward = vForward;

		if (s.fPerturb < fWant)
			s.fPerturb = LTMIN(fWant, s.fPerturb + g_pWeaponDB->GetFloat(s.hData, WDB_WEAPON_fPerturbIncreaseRate) * dt);
		else
			s.fPerturb = LTMAX(fWant, s.fPerturb - g_pWeaponDB->GetFloat(s.hData, WDB_WEAPON_fPerturbDecreaseRate) * dt);
		s.fPerturb = LTCLAMP(s.fPerturb, 0.0f, 1.0f);
	}

	// CPlayerMgr::StartWeaponRecoil, on player 2's view.
	static void Kick(float& fPitch, float& fYaw)
	{
		HAMMODATA hAmmoData = g_pWeaponDB->GetAmmoData(s.hAmmo, !USE_AI_DATA);
		const float fKick = g_pWeaponDB->GetFloat(s.hData, WDB_WEAPON_fFireRecoilKick) *
			g_pWeaponDB->GetFloat(hAmmoData, WDB_AMMO_fFireRecoilMult);
		float fYawRatio = LTCLAMP(g_pWeaponDB->GetFloat(s.hData, WDB_WEAPON_fFireRecoilYawRatio), 0.0f, 1.0f);
		const float fDelta = fKick * GetConsoleFloat("CamRecoilScale", 0.2f);
		s.fRecoil = LTMIN(s.fRecoil + fDelta * GetConsoleFloat("CamRecoilFactor", 0.2f),
			GetConsoleFloat("CamRecoilMax", 5.0f));
		s.fSinceShot = 0.0f;
		fPitch += DEG2RAD((GetRandom(-fDelta, fDelta) - fDelta * 0.5f) * (1.0f - fYawRatio));
		fYaw += DEG2RAD(GetRandom(-fDelta, fDelta) * fYawRatio);
	}

	// The server resolves it: CPlayerObj::HandleSplitFire.
	static void SendShot(HWEAPON hWeapon, HAMMO hAmmo, const LTVector& vPos, const LTVector& vDir,
		float fPerturb, bool bLeft)
	{
		const uint8 nSeed = (uint8)GetRandom(2, 255);		// 1 means something special to srand
		CAutoMessage cMsg;
		cMsg.Writeuint8(MID_SPLITSCREEN);
		cMsg.Writeuint8(kSplitMsg_Fire);
		cMsg.WriteDatabaseRecord(g_pLTDatabase, hWeapon);
		cMsg.WriteDatabaseRecord(g_pLTDatabase, hAmmo);
		cMsg.WriteLTVector(vPos);
		cMsg.WriteLTVector(vDir);
		cMsg.Writeuint8(nSeed);
		cMsg.Writeuint8(s.nPerturbCount);
		cMsg.Writeuint8((uint8)(fPerturb * 255.0f));
		cMsg.Writeuint32(g_pGameClientShell->GetServerRealTimeMS());
		cMsg.Writebool(bLeft);
		g_pLTClient->SendToServer(cMsg.Read(), MESSAGE_GUARANTEED);
	}

	// After the eye is placed: the shots whose key frames came, and the guns into the hands.
	static void Finish(const LTVector& vEye, float& fPitch, float& fYaw, const Motion& motion, float dt)
	{
		if (!s.hWeapon || !s_hBody)
			return;
		const LTVector vForward = LTRotation(fPitch, fYaw, 0.0f).Forward();
		if (dt > 0.0f)
		{
			UpdateAccuracy(motion, vForward, dt);
			const float fGoal = s.bAiming ? 1.0f : 0.0f;
			s.fZoom += LTCLAMP(fGoal - s.fZoom, -dt / kAimTime, dt / kAimTime);
		}

		for (; s.nPendingShots > 0; --s.nPendingShots)
		{
			if (!IsGun() || (InfiniteClip() ? s.nTotal <= 0 : s.nClip <= 0))
				continue;
			SendShot(s.hWeapon, s.hAmmo, vEye, vForward, s.fPerturb, s.bPendingLeft);
			s.nPerturbCount = (uint8)(s.nPerturbCount + g_pWeaponDB->GetInt32(s.hData, WDB_WEAPON_nVectorsPerRound));
			if (!InfiniteClip())
				--s.nClip;
			Log("gun shot %d %s clip=%d perturb=%.2f view=%.3f,%.3f\n", ++s_nShots,
				g_pWeaponDB->GetRecordName(s.hWeapon), s.nClip, s.fPerturb, fPitch, fYaw);
			Kick(fPitch, fYaw);
		}

		// The grenade leaves from the eye, raised by its FireElevation (CClientWeapon::GetFireVectors).
		for (; s.nPendingThrows > 0; --s.nPendingThrows)
		{
			HWEAPON hGrenade = Grenade();
			if (!hGrenade || GrenadeCount() <= 0)
				continue;
			HWEAPONDATA hData = g_pWeaponDB->GetWeaponData(hGrenade, !USE_AI_DATA);
			HAMMO hAmmo = g_pWeaponDB->GetRecordLink(hData, WDB_WEAPON_rAmmoName);
			HAMMODATA hAmmoData = g_pWeaponDB->GetAmmoData(hAmmo, !USE_AI_DATA);
			LTRotation rRot(fPitch, fYaw, 0.0f);
			if ((AmmoType)g_pWeaponDB->GetInt32(hAmmoData, WDB_AMMO_nType) == PROJECTILE)
			{
				HRECORD hFX = g_pWeaponDB->GetRecordLink(hAmmoData, WDB_AMMO_sProjectileFX);
				const float fAngle = hFX ? g_pFXDB->GetFloat(hFX, FXDB_fFireElevation) : 0.0f;
				if (fAngle > 0.0f)
					rRot.Rotate(rRot.Right(), -DEG2RAD(fAngle));
			}
			SendShot(hGrenade, hAmmo, vEye, rRot.Forward(), 0.0f, false);
			--s_anGrenades[s.nGrenade];
			Log("grenade thrown %s left=%d\n", g_pWeaponDB->GetRecordName(hGrenade), GrenadeCount());
		}

		// The blow comes from the key's node if it names one, aimed where the body faces.
		for (; s.nPendingMelee > 0; --s.nPendingMelee)
		{
			HWEAPON hMelee = g_pWeaponDB->GetUnarmedRecord();
			if (!hMelee || !s.hMeleeAmmo)
			{
				Log("melee key without ammo\n");
				continue;
			}
			LTVector vPos = vEye, vDir = vForward;
			HMODELNODE hNode = INVALID_MODEL_NODE;
			LTTransform t;
			if (s.szMeleeNode[0] && g_pModelLT->GetNode(s_hBody, s.szMeleeNode, hNode) == LT_OK &&
				g_pModelLT->GetNodeTransform(s_hBody, hNode, t, true) == LT_OK)
			{
				vPos = t.m_vPos;
				LTRotation rBody;
				g_pLTClient->GetObjectRotation(s_hBody, &rBody);
				vDir = rBody.Forward();
			}
			SendShot(hMelee, s.hMeleeAmmo, vPos, vDir, 0.0f, false);
			Log("melee blow %s node=%s\n", g_pWeaponDB->GetRecordName(s.hMeleeAmmo), s.szMeleeNode);
		}

		HMODELANIM hAnim = INVALID_MODEL_ANIM;
		g_pModelLT->GetCurAnim(s_hBody, s_pUpper->GetTrackerID(), hAnim);
		const bool bNewAnim = hAnim != s.hLastAnim;
		char szAnim[64] = "";
		if (bNewAnim && hAnim != INVALID_MODEL_ANIM)
			g_pModelLT->GetAnimName(s_hBody, hAnim, szAnim, LTARRAYSIZE(szAnim));
		s.hLastAnim = hAnim;

		for (int i = 0; i < kHands; ++i)
		{
			HOBJECT hModel = s.aModel[i];
			if (!hModel)
				continue;
			LTTransform t;
			if (g_pModelLT->GetSocketTransform(s_hBody, s.aSocket[i], t, true) == LT_OK)
				g_pLTClient->SetObjectTransform(hModel, LTRigidTransform(t.m_vPos, t.m_rRot));
			if (!szAnim[0])
				continue;
			// The gun plays the animation of the same name, CClientWeapon::SetWeaponModelAnimation.
			HMODELANIM hGunAnim;
			if (g_pModelLT->GetAnimIndex(hModel, szAnim, hGunAnim) == LT_OK ||
				g_pModelLT->GetAnimIndex(hModel,
					g_pWeaponDB->GetString(s.hData, WDB_GLOBAL_sDefaultAnimationName), hGunAnim) == LT_OK)
			{
				g_pModelLT->SetCurAnim(hModel, MAIN_TRACKER, hGunAnim, true);
				g_pModelLT->SetPlaying(hModel, MAIN_TRACKER, true);
				g_pModelLT->SetLooping(hModel, MAIN_TRACKER, !s.bSemi);
			}
		}
	}

	// Shown only while player 2's view is drawn.
	static void ShowView(bool bShow)
	{
		if (!s_hBody || !s.hWeapon)
			return;
		const uint32 nShow = bShow ? FLAG_VISIBLE : 0;
		g_pCommonLT->SetObjectFlags(s_hBody, OFT_Flags, nShow, FLAG_VISIBLE);
		for (int i = 0; i < kHands; ++i)
		{
			if (s.aModel[i])
				g_pCommonLT->SetObjectFlags(s.aModel[i], OFT_Flags, nShow, FLAG_VISIBLE);
		}
	}

	// CAccuracyMgr::GetCurrentWeaponPerturb, and hidden behind a scope that brings its own.
	static bool Crosshair(float& fSpread)
	{
		fSpread = 0.0f;
		if (!s.hWeapon)
			return false;
		if (s.hScope && s.fZoom > 0.5f && !g_pWeaponDB->GetBool(s.hScope, WDB_MOD_bShowCrosshair))
			return false;
		const LTVector2 v = g_pWeaponDB->GetVector2(s.hData, WDB_WEAPON_v2Perturb);
		if (v.x <= v.y && v.y > 0)
			fSpread = v.x + (v.y - v.x) * s.fPerturb;
		return true;
	}

	static float Zoom()
	{
		if (!s.hScope || s.fZoom <= 0.0f)
			return 1.0f;
		const float fMag = LTMAX(g_pWeaponDB->GetFloat(s.hScope, WDB_MOD_fMagPower), 1.0f);
		return 1.0f / (1.0f + s.fZoom * (1.0f / fMag - 1.0f));
	}
}
