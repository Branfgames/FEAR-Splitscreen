// Down, revive and bleed-out for both players. Included by SplitSeatServer.inl.
//
// Owner's rules: a player whose health runs out goes down. The partner holds Use beside them for
// 4 seconds to revive them at half health. Nobody revives them within 30 seconds: they get up next
// to the partner with full health. Both down: player 1 dies the stock way and the game reloads.
//
// Down is the destructible's dead flag plus m_bSplitDowned. Patches keep a downed player out of the
// stock death (CCharacter::UpdateAnimation), keep clients from seeing them as dead
// (CCharacter::CreateSpecialFX: no ragdoll, death materials or corpse fade, which a revive could
// not undo), and make IsAlive false, so firing, pickups, use and AI treat them as out.

#include "AIBlackBoard.h"

namespace
{
	const float kSplitBleedOutS = 30.0f;
	const float kSplitReviveHealth = 0.5f;
	const float kSplitReviveReach = 160.0f;		// the client asks within 120, plus lag
}

// No side effects: would a killing blow put this player down rather than kill them?
bool CPlayerObj::SplitWouldHoldDeath()
{
	if (IsMultiplayerGameServer())
		return false;
	if (IsSplitSeat())
		return true;		// player 2 never dies; both down ends through player 1
	if (!GetClient())
		return false;
	CPlayerObj* pSeat = FindSplitSeat();
	return pSeat && !pSeat->m_bSplitDowned;
}

// From CCharacter::UpdateAnimation, every frame the player is dead. True: skip the stock death.
bool CPlayerObj::SplitHoldDeath()
{
	if (!SplitWouldHoldDeath())
	{
		if (m_bSplitDowned && !IsSplitSeat())
		{
			m_bSplitDowned = false;		// once: the stock death owns player 1 from here
			SplitServerLog("player1 dies: both down\n");
		}
		return false;
	}
	if (!m_bSplitDowned && !IsSplitSeat())
	{
		m_bSplitDowned = true;
		m_fSplitDownTime = 0.0f;
		m_Arsenal.HideWeapons(true);
		CreateSpecialFX(true);
		SplitServerLog("player1 down hp=%.1f\n", m_damage.GetHitPoints());
		SplitEndOwnSlowMo();
	}
	return true;
}

void CPlayerObj::SplitRevive(float fHealth)
{
	m_damage.ClearProgressiveDamage();
	m_damage.SetDead(false);
	m_damage.SetHitPoints(LTMAX(1.0f, m_damage.GetMaxHitPoints() * fHealth));
	m_bSplitDowned = false;
	m_fSplitDownTime = 0.0f;
	m_Arsenal.HideWeapons(false);
	CreateSpecialFX(true);
}

static void SplitPartnerSpot(CPlayerObj& partner, LTVector& vPos, LTRotation& rRot)
{
	LTRigidTransform t;
	g_pLTServer->GetObjectTransform(partner.m_hObject, &t);
	vPos = t.m_vPos - t.m_rRot.Forward() * SPLIT_SPAWN_DIST;		// behind: the partner faces the fight
	rRot = t.m_rRot;
	IntersectQuery query;
	IntersectInfo info;
	query.m_From = t.m_vPos;
	query.m_To = vPos;
	query.m_Flags = IGNORE_NONSOLID | INTERSECT_HPOLY;
	if (g_pLTServer->IntersectSegment(query, &info))
		vPos = t.m_vPos;
}

// The seat calls this every frame with player 1: it owns both players' timers.
void CPlayerObj::UpdateSplitDown(CPlayerObj& player1)
{
	const float dt = GameTimeTimer::Instance().GetTimerElapsedS();
	if (!m_bSplitDowned && m_damage.IsDead())
	{
		m_bSplitDowned = true;
		m_fSplitDownTime = 0.0f;
		// Player 1 sees player 2 crouched and unarmed.
		m_Arsenal.HideWeapons(true);
		CreateSpecialFX(true);
		SplitServerLog("seat2 down hp=%.1f player1 %s\n", m_damage.GetHitPoints(),
			player1.m_bSplitDowned ? "is down too" : "is up");
		SplitEndOwnSlowMo();
	}
	else if (m_bSplitDowned)
	{
		m_fSplitDownTime += dt;
		if (m_fSplitDownTime >= kSplitBleedOutS && player1.IsAlive())
		{
			SplitRevive(1.0f);
			PlaceSplitSeat(player1);
			SplitServerLog("seat2 bled out, up beside player 1 hp=%.1f\n", m_damage.GetHitPoints());
		}
	}

	if (player1.m_bSplitDowned && !m_bSplitDowned)
	{
		player1.m_fSplitDownTime += dt;
		if (player1.m_fSplitDownTime >= kSplitBleedOutS)
		{
			LTVector vPos;
			LTRotation rRot;
			SplitPartnerSpot(*this, vPos, rRot);
			player1.SplitRevive(1.0f);
			player1.Teleport(vPos, rRot);
			SplitServerLog("player1 bled out, up beside player 2 hp=%.1f\n", player1.m_damage.GetHitPoints());
		}
	}
}

static bool SplitInReach(CPlayerObj& a, CPlayerObj& b)
{
	LTVector va, vb;
	g_pLTServer->GetObjectPos(a.m_hObject, &va);
	g_pLTServer->GetObjectPos(b.m_hObject, &vb);
	if (va.Dist(vb) <= kSplitReviveReach)
		return true;
	SplitServerLog("revive refused, %.0f away\n", va.Dist(vb));
	return false;
}

// "this" is the downed player, the other one holds Use.
void CPlayerObj::HandleSplitRevive(CPlayerObj& reviver)
{
	if (!m_bSplitDowned || !reviver.IsAlive() || !SplitInReach(*this, reviver))
		return;
	const float fDown = m_fSplitDownTime;
	SplitRevive(kSplitReviveHealth);
	SplitServerLog("%s revived hp=%.1f after %.1fs\n", IsSplitSeat() ? "seat2" : "player1",
		m_damage.GetHitPoints(), fDown);
}

// Player 2's D-pad down, as player 1's: CGameServerShell::HandlePlayerGear's kGearUse.
void CPlayerObj::HandleSplitGear(ILTMessage_Read* pMsg)
{
	HGEAR hGear = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetGearCategory());
	if (!hGear || !IsAlive() || g_pGameServerShell->IsPaused())
		return;
	const float fBefore = m_damage.GetHitPoints();
	const bool bUsed = m_Inventory.UseGear(hGear, false);
	SplitServerLog("seat2 gear %s %s hp=%.1f->%.1f\n", g_pWeaponDB->GetRecordName(hGear), bUsed ? "used" : "not used",
		fBefore, m_damage.GetHitPoints());
}

// Test runs only (FEAR_SPLIT_LOG set): bullet damage through the normal damage path.
void CPlayerObj::SplitTestHurt(float fAmount)
{
	char szLog[MAX_PATH];
	if (!SplitTestEnv("FEAR_SPLIT_LOG", szLog, MAX_PATH) || !IsAlive())
		return;
	DamageStruct damage;
	damage.eType = DT_BULLET;
	damage.fDamage = fAmount;
	const float fBefore = m_damage.GetHitPoints(), fArmor = m_damage.GetArmorPoints();
	damage.DoDamage(m_hObject, m_hObject);
	SplitServerLog("%s test hurt %.0f: hp=%.1f->%.1f armor=%.1f->%.1f dead=%d\n", IsSplitSeat() ? "seat2" : "player1",
		fAmount, fBefore, m_damage.GetHitPoints(), fArmor, m_damage.GetArmorPoints(), m_damage.IsDead() ? 1 : 0);
}

// Test runs: who the AI near player 2 are after, and every hit player 2 takes. Every 2 s.
void CPlayerObj::SplitLogThreat(CPlayerObj& player1)
{
	static int s_nLog = -1;
	if (s_nLog < 0)
	{
		char szLog[MAX_PATH];
		s_nLog = SplitTestEnv("FEAR_SPLIT_LOG", szLog, MAX_PATH) ? 1 : 0;
	}
	if (!s_nLog)
		return;
	static float s_fLastHP = -1.0f;
	const float fHP = m_damage.GetHitPoints() + m_damage.GetArmorPoints();
	if (s_fLastHP >= 0.0f && fHP < s_fLastHP - 0.01f)
	{
		char szBy[64] = "?";
		HOBJECT hBy = m_damage.GetLastDamager();
		if (hBy)
			g_pLTServer->GetObjectName(hBy, szBy, LTARRAYSIZE(szBy));
		SplitServerLog("seat2 hurt by %s (%s) hp+armor %.1f->%.1f\n", szBy, IsAI(hBy) ? "AI" : "other", s_fLastHP, fHP);
	}
	s_fLastHP = fHP;

	static double s_fNext = 0.0;
	const double fNow = RealTimeTimer::Instance().GetTimerAccumulatedS();
	if (fNow < s_fNext)
		return;
	s_fNext = fNow + 2.0;
	LTVector vMe;
	g_pLTServer->GetObjectPos(m_hObject, &vMe);
	CTList<CCharacter*> lstChars;
	int nAI = 0, nOnP1 = 0, nOnP2 = 0, nOther = 0, nNone = 0;
	if (g_pCharacterMgr->FindCharactersWithinRadius(&lstChars, vMe, 2500.0f, NULL))
	{
		for (CCharacter** pp = lstChars.GetItem(TLIT_FIRST); pp; pp = lstChars.GetItem(TLIT_NEXT))
		{
			CCharacter* pChar = *pp;
			if (!pChar || !IsAI(pChar->m_hObject) || !pChar->IsAlive())
				continue;
			CAI* pAI = (CAI*)pChar;
			HOBJECT hTarget = pAI->GetAIBlackBoard() ? pAI->GetAIBlackBoard()->GetBBTargetObject() : NULL;
			++nAI;
			if (!hTarget)					++nNone;
			else if (hTarget == m_hObject)	++nOnP2;
			else if (hTarget == player1.m_hObject) ++nOnP1;
			else							++nOther;
		}
	}
	SplitServerLog("threat ai=%d on_p1=%d on_p2=%d other=%d none=%d p2hp=%.1f\n", nAI, nOnP1, nOnP2, nOther, nNone, fHP);
}

// The seat's health, then player 1's down state.
void CPlayerObj::WriteSplitHealth(ILTMessage_Write* pMsg, CPlayerObj& player1)
{
	pMsg->Writefloat(m_damage.GetHitPoints());
	pMsg->Writefloat(m_damage.GetMaxHitPoints());
	pMsg->Writefloat(m_damage.GetArmorPoints());
	pMsg->Writefloat(m_damage.GetMaxArmorPoints());
	pMsg->Writebool(m_bSplitDowned);
	pMsg->Writefloat(m_bSplitDowned ? LTMAX(0.0f, kSplitBleedOutS - m_fSplitDownTime) : 0.0f);
	HGEAR hMedkit = g_pWeaponDB->GetGearRecord("MedKit");
	pMsg->Writeuint8((uint8)(hMedkit ? LTMIN(m_Inventory.GetGearCount(hMedkit), 255) : 0));
	pMsg->Writebool(player1.m_bSplitDowned);
	pMsg->Writefloat(player1.m_bSplitDowned ? LTMAX(0.0f, kSplitBleedOutS - player1.m_fSplitDownTime) : 0.0f);
}
