// Server half of player 2. Included once, at the end of PlayerObj.cpp.
//
// Player 2 is a real CPlayerObj without an engine client, so AI, triggers and damage code see a
// player. The client simulates the movement (as it does for player 1) and reports it here.

namespace
{
	bool SplitInBox(const LTVector& v, const LTVector& vMin, const LTVector& vMax)
	{
		return v.x >= vMin.x && v.y >= vMin.y && v.z >= vMin.z && v.x <= vMax.x && v.y <= vMax.y && v.z <= vMax.z;
	}

	// Is there room for a player at vTo, reachable from player 1 and with a floor under it?
	bool SplitSpotIsFree(HOBJECT hPlayer1, HOBJECT hPlayer2, const LTVector& vFrom, const LTVector& vTo)
	{
		HOBJECT hIgnore[] = { hPlayer1, hPlayer2, NULL };
		IntersectQuery query;
		IntersectInfo info;
		query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
		query.m_FilterFn = ObjListFilterFn;
		query.m_pUserData = hIgnore;

		query.m_From = vFrom;
		query.m_To = vFrom + (vTo - vFrom) * 1.4f;	// leave room for the player's radius
		if (g_pLTServer->IntersectSegment(query, &info))
			return false;

		query.m_From = vTo;
		query.m_To = vTo - LTVector(0.0f, 200.0f, 0.0f);
		return g_pLTServer->IntersectSegment(query, &info);
	}
}

#include "SplitGunServer.inl"
#include "SplitSaveServer.inl"
#include "SplitCampaignServer.inl"
#include "SplitDownServer.inl"
#include "SplitSlowMoServer.inl"
#include "SplitFlashServer.inl"

CPlayerObj* CPlayerObj::FindSplitSeat()
{
	for (PlayerObjList::const_iterator it = m_lstPlayerObjs.begin(); it != m_lstPlayerObjs.end(); ++it)
	{
		if ((*it)->m_nSplitSeat && (*it)->m_hObject)
			return *it;
	}
	return NULL;
}

void CPlayerObj::PlaceSplitSeat(CPlayerObj& player1)
{
	LTVector vBase;
	LTRotation rBase;
	g_pLTServer->GetObjectPos(player1.m_hObject, &vBase);
	g_pLTServer->GetObjectRotation(player1.m_hObject, &rBase);

	LTVector vRight = rBase.Right(), vForward = rBase.Forward();
	vRight.y = vForward.y = 0.0f;
	const LTVector aDirs[] = { vRight, -vRight, -vForward, vForward };

	// With no room (a lift, a vent) both stand in the same place: they don't block each other.
	LTVector vSpot = vBase;
	for (uint32 i = 0; i < LTARRAYSIZE(aDirs); ++i)
	{
		const LTVector vTry = vBase + aDirs[i] * SPLIT_SPAWN_DIST;
		if (SplitSpotIsFree(player1.m_hObject, m_hObject, vBase, vTry))
		{
			vSpot = vTry;
			break;
		}
	}
	Teleport(vSpot, rBase);
}

bool CPlayerObj::CreateSplitSeat(CPlayerObj& player1)
{
	ObjectCreateStruct ocs;
	ocs.m_Rotation.Init();
	g_pLTServer->GetObjectPos(player1.m_hObject, &ocs.m_Pos);
	ocs.m_Flags = 0;
	ocs.m_UserData = 0;		// no GameClientData: PostPropRead marks this as a seat

	HCLASS hClass = g_pLTServer->GetClass("CPlayerObj");
	CPlayerObj* pSeat = hClass ? (CPlayerObj*)g_pLTServer->CreateObject(hClass, &ocs) : NULL;
	if (!pSeat)
		return false;

	pSeat->SetModel(player1.GetModel());
	// Not solid on the server. The engine lets lifts and doors move through a player that has a
	// connection (that client pushes itself), but a solid seat stops them: on Alma it stalled the
	// opening lift and player 1 was killed. The local body collides, shots hit the hit box, and
	// triggers only need TOUCH_NOTIFY.
	pSeat->m_dwFlags &= ~FLAG_SOLID;
	pSeat->m_dwFlags |= FLAG_TOUCH_NOTIFY;
	pSeat->SetPlayerState(ePlayerState_Alive, false);	// also resets the model
	pSeat->m_Animator.Disable();						// the client drives the animation
	pSeat->CreateSpecialFX(true);
	pSeat->PlaceSplitSeat(player1);

	// Player 2 takes damage like player 1, and goes down instead of dying (SplitDownServer.inl).
	pSeat->m_bGodMode = false;
	pSeat->m_damage.SetCanDamage(true);
	// Test runs that put player 2 among enemies on purpose (the ladder sweep): FEAR_SPLIT_P2GOD.
	char szTest[MAX_PATH];
	if (SplitTestEnv("FEAR_SPLIT_LOG", szTest, MAX_PATH) &&
		SplitTestEnv("FEAR_SPLIT_P2GOD", szTest, MAX_PATH))
	{
		pSeat->m_damage.SetCanDamage(false);
		SplitServerLog("seat2 test: can't be hurt\n");
	}
	// Screenshot runs (+SplitBot 28) start straight in a level: player 1 gets a rifle and can't be hurt.
	if (SplitTestEnv("FEAR_SPLIT_LOG", szTest, MAX_PATH) &&
		SplitTestEnv("FEAR_SPLIT_SHOTS", szTest, MAX_PATH))
	{
		player1.m_damage.SetCanDamage(false);
		if (HWEAPON hRifle = g_pWeaponDB->GetWeaponRecord("Assault Rifle"))
			player1.m_Arsenal.ObtainWeapon(hRifle, NULL, 400, true);
		SplitServerLog("player1 test: rifle, can't be hurt\n");
	}
	SplitServerLog("seat2 created hp=%.1f/%.1f armor=%.1f\n", pSeat->m_damage.GetHitPoints(),
		pSeat->m_damage.GetMaxHitPoints(), pSeat->m_damage.GetArmorPoints());
	return true;
}

bool CPlayerObj::UpdateSplitSeat()
{
	if (GetPlayerState() != ePlayerState_Alive)
		return false;

	CPlayerObj* pPlayer1 = NULL;
	for (PlayerObjList::const_iterator it = m_lstPlayerObjs.begin(); it != m_lstPlayerObjs.end(); ++it)
	{
		if ((*it)->GetClient())
		{
			pPlayer1 = *it;
			break;
		}
	}
	if (!pPlayer1)
		return false;

	// Fell out of the world: back to player 1, if player 1 is somewhere worth going.
	LTVector vPos, vP1, vMin, vMax;
	g_pLTServer->GetWorldBox(vMin, vMax);
	g_pLTServer->GetObjectPos(m_hObject, &vPos);
	g_pLTServer->GetObjectPos(pPlayer1->m_hObject, &vP1);
	if (!SplitInBox(vPos, vMin, vMax) && SplitInBox(vP1, vMin, vMax) && pPlayer1->IsAlive())
	{
		PlaceSplitSeat(*pPlayer1);
		g_pLTServer->GetObjectPos(m_hObject, &vPos);
	}

	UpdateSplitArsenal(*pPlayer1);
	m_Inventory.Update();		// the slow-mo meter's drain and recharge, as in CPlayerObj::Update
	UpdateSplitDown(*pPlayer1);
	SplitLogThreat(*pPlayer1);
	SplitLogSlowMo(*pPlayer1);
	UpdateSplitFlashlight();
	UpdateConsoleVars();
	CCharacter::UpdateMovement(false);
	m_NodeTrackerContext.UpdateNodeTrackers(EngineTimer(m_hObject).GetTimerElapsedS());

	CAutoMessage cMsg;
	cMsg.Writeuint8(MID_SPLITSCREEN);
	cMsg.Writeuint8(kSplitMsg_State);
	cMsg.WriteObject(m_hObject);
	cMsg.WriteDatabaseRecord(g_pLTDatabase, GetModel());
	cMsg.Writeuint8(m_nSplitMoveCode);
	cMsg.WriteLTVector(vPos);
	cMsg.Writefloat(Eul_FromQuat(m_tfTrueCameraView.m_rRot, EulOrdYXZr).x);
	// Player 1's tuning, so that level and difficulty changes apply to both.
	cMsg.Writefloat(pPlayer1->m_fWalkVel);
	cMsg.Writefloat(pPlayer1->m_fRunVel);
	cMsg.Writefloat(pPlayer1->m_fJumpVel * pPlayer1->m_fJumpMultiplier);
	cMsg.Writefloat(pPlayer1->m_fCrawlVel);
	cMsg.Writefloat(pPlayer1->m_fBaseMoveAccel);
	cMsg.Writefloat(pPlayer1->m_fGravity);
	WriteSplitArsenal(cMsg);
	WriteSplitHealth(cMsg, *pPlayer1);
	WriteSplitSlowMo(cMsg);
	g_pLTServer->SendToClient(cMsg.Read(), pPlayer1->GetClient(), MESSAGE_GUARANTEED);

	m_bFirstUpdate = false;
	return true;
}

void CPlayerObj::HandleSplitMove(ILTMessage_Read* pMsg)
{
	const uint8 nCode = pMsg->Readuint8();
	const LTVector vNew = pMsg->ReadLTVector();
	const LTVector vVel = pMsg->ReadLTVector();
	const bool bOnGround = pMsg->Readbool();
	const float fPitch = pMsg->Readfloat();
	const float fYaw = pMsg->Readfloat();
	const LTVector vEye = pMsg->ReadLTVector();
	m_bIsCrouched = pMsg->Readbool();
	m_LeanNodeController.SetLeanAngle(pMsg->Readfloat());	// for the hit box
	const bool bAnim = pMsg->Readbool();
	if (bAnim)
		ClientAnimationUpdate(pMsg);

	// Sent before the last teleport reached the client: stale.
	if (nCode != m_nSplitMoveCode || g_pGameServerShell->IsPaused())
		return;

	SetOnGround(bOnGround);
	m_vLastVelocity = vVel;

	LTVector vCur;
	g_pLTServer->GetObjectPos(m_hObject, &vCur);
	m_PlayerRigidBody.Update(vNew);
	if (!vCur.NearlyEquals(vNew, 0.1f))
	{
		g_pLTServer->Physics()->MoveObject(m_hObject, vNew, 0);
		LTVector vResult;
		g_pLTServer->GetObjectPos(m_hObject, &vResult);
		if (vResult != vNew)
			g_pLTServer->SetObjectPos(m_hObject, vNew);
	}
	m_vLastClientPos = vNew;
	static DWORD s_nLastLog = 0;
	if (GetTickCount() - s_nLastLog > 1000)
	{
		s_nLastLog = GetTickCount();
		LTVector vNow;
		g_pLTServer->GetObjectPos(m_hObject, &vNow);
		uint32 nFlags = 0;
		g_pCommonLT->GetObjectFlags(m_hObject, OFT_Flags, nFlags);
		SplitServerLog("seat2 srvmove want=%.0f,%.0f,%.0f was=%.0f,%.0f,%.0f now=%.0f,%.0f,%.0f flags=%08x dead=%d\n",
			vNew.x, vNew.y, vNew.z, vCur.x, vCur.y, vCur.z, vNow.x, vNow.y, vNow.z, nFlags, m_damage.IsDead() ? 1 : 0);
	}

	const LTRotation rView(fPitch, fYaw, 0.0f);
	g_pLTServer->RotateObject(m_hObject, LTRotation(0.0f, fYaw, 0.0f));
	m_NodeTrackerContext.EnableTrackerGroup(kTrackerGroup_AimAt);
	m_NodeTrackerContext.SetTrackedTarget(kTrackerGroup_AimAt, vEye + rView.Forward() * 10000.0f);
	m_tfTrueCameraView.m_rRot = m_tfCameraView.m_rRot = rView;
	m_tfTrueCameraView.m_vPos = m_tfCameraView.m_vPos = vEye;
}

void CPlayerObj::HandleSplitMessage(ILTMessage_Read* pMsg)
{
	// "this" is player 1, whose connection carried the message.
	if (IsMultiplayerGameServer() || !GetClient())
		return;

	const uint8 nMsg = pMsg->Readuint8();
	CPlayerObj* pSeat = FindSplitSeat();

	switch (nMsg)
	{
	case kSplitMsg_Want:
		if (!pSeat && !m_bFirstUpdate && GetPlayerState() == ePlayerState_Alive)
			CreateSplitSeat(*this);
		break;
	case kSplitMsg_Trackers:
		if (pSeat)
			pSeat->ClientAnimationAddTrackers(pMsg);
		break;
	case kSplitMsg_Move:
		if (pSeat)
		{
			pSeat->HandleSplitMove(pMsg);
			// Each player's gun model, for the other's view: a save loaded from the menu loses it.
			if (m_Arsenal.SplitEnsureHandModel())
				SplitServerLog("player1 gun model re-attached (%s)\n", m_Arsenal.GetCurWeaponRecord() ?
					g_pWeaponDB->GetRecordName(m_Arsenal.GetCurWeaponRecord()) : "none");
			if (pSeat->m_Arsenal.SplitEnsureHandModel())
				SplitServerLog("seat2 gun model re-attached\n");
		}
		break;
	case kSplitMsg_Fire:
		if (pSeat)
			pSeat->HandleSplitFire(pMsg);
		break;
	case kSplitMsg_Reload:
		if (pSeat)
			pSeat->HandleSplitReload();
		break;
	case kSplitMsg_NextWeapon:
		if (pSeat)
			pSeat->HandleSplitNextWeapon();
		break;
	case kSplitMsg_Activate:
		if (pSeat)
			pSeat->HandleSplitActivate(pMsg);
		break;
	case kSplitMsg_Revive:
		if (pSeat)
			pSeat->HandleSplitRevive(*this);
		break;
	case kSplitMsg_Gear:
		if (pSeat)
			pSeat->HandleSplitGear(pMsg);
		break;
	case kSplitMsg_TestP1Use:
	{
		HOBJECT hItem = pMsg->ReadObject();
		char szLog[MAX_PATH];
		if (hItem && SplitTestEnv("FEAR_SPLIT_LOG", szLog, MAX_PATH))
		{
			g_pCmdMgr->QueueMessage(this, g_pLTServer->HandleToObject(hItem), "ACTIVATE");
			SplitServerLog("player1 test use item\n");
		}
		break;
	}
	case kSplitMsg_ReviveP1:
		if (pSeat)
			HandleSplitRevive(*pSeat);
		break;
	case kSplitMsg_TestHurt:
	{
		const float fAmount = pMsg->Readfloat();
		CPlayerObj* pWho = pMsg->Readuint8() ? this : pSeat;
		if (pWho)
			pWho->SplitTestHurt(fAmount);
		break;
	}
	case kSplitMsg_SlowMo:
		if (pSeat)
			pSeat->HandleSplitSlowMo(*this);
		break;
	case kSplitMsg_Flashlight:
	{
		const bool bOn = pMsg->Readbool();
		if (pSeat)
			pSeat->SplitSetFlashlight(bOn);
		break;
	}
	case kSplitMsg_TestP1At:
	{
		const LTVector vAt = pMsg->ReadLTVector();
		const float fYaw = pMsg->Readfloat();
		char szLog[MAX_PATH];
		if (SplitTestEnv("FEAR_SPLIT_LOG", szLog, MAX_PATH))
		{
			Teleport(vAt, LTRotation(0.0f, fYaw, 0.0f));
			SplitServerLog("player1 test put at %.0f,%.0f,%.0f\n", vAt.x, vAt.y, vAt.z);
		}
		break;
	}
	case kSplitMsg_Regroup:
		if (pSeat && !pSeat->m_bSplitDowned)
			pSeat->PlaceSplitSeat(*this);
		break;
	case kSplitMsg_DropWeapon:
		// Stock CPlayerObj::DropCurrentWeapon, as player 1's drop does: a pickup at the eye, then unarmed
		// or the next gun. Only a real gun (not bare hands), and not while down.
		if (pSeat && !pSeat->m_bSplitDowned && SplitIsGun(pSeat->m_Arsenal.GetCurWeaponRecord()))
		{
			const char* pszWas = g_pWeaponDB->GetRecordName(pSeat->m_Arsenal.GetCurWeaponRecord());
			pSeat->DropCurrentWeapon();
			HWEAPON hNow = pSeat->m_Arsenal.GetCurWeaponRecord();
			SplitServerLog("seat2 drop %s now=%s\n", pszWas, hNow ? g_pWeaponDB->GetRecordName(hNow) : "none");
		}
		break;
	}
}
