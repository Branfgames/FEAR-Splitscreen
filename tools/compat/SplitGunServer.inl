// Player 2's weapons, server half. Included by SplitSeatServer.inl.
//
// The seat has a real arsenal and inventory of its own (owner's choice). It starts each level with a
// copy of player 1's weapons and ammo, then picks things up itself: touch, or Use to swap.
#include "WeaponItems.h"

namespace
{
	bool SplitIsGun(HWEAPON hWeapon)
	{
		return hWeapon && hWeapon != g_pWeaponDB->GetUnarmedRecord() &&
			hWeapon != g_pServerDB->GetPlayerDefaultWeapon() &&
			!g_pWeaponDB->GetBool(g_pWeaponDB->GetWeaponData(hWeapon, !USE_AI_DATA), WDB_WEAPON_bIsGrenade);
	}

	bool SplitHave(CArsenal& arsenal, HWEAPON hWeapon)
	{
		CWeapon* pWeapon = hWeapon ? arsenal.GetWeapon(hWeapon) : NULL;
		return pWeapon && pWeapon->Have();
	}

	void SplitServerLog(const char* fmt, ...)
	{
		char szLog[MAX_PATH];
		if (!SplitTestEnv("FEAR_SPLIT_LOG", szLog, MAX_PATH))
			return;
		if (FILE* f = fopen(szLog, "a"))
		{
			va_list a;
			va_start(a, fmt);
			vfprintf(f, fmt, a);
			va_end(a);
			fclose(f);
		}
	}
}

void CPlayerObj::UpdateSplitArsenal(CPlayerObj& player1)
{
	CArsenal& from = player1.m_Arsenal;

	// Player 2 owns what it carries (owner's choice). The seat is new on each level, so it starts
	// with a copy of player 1's weapons and ammo, once. After that, only its own pickups count.
	// A save or level change that carried player 2 gives that back instead (SplitSaveServer.inl).
	if (m_aSplitAmmoSeen.empty() && SplitApplySaved(player1))
		m_aSplitAmmoSeen.assign(1, 1);
	if (m_aSplitAmmoSeen.empty())
	{
		m_aSplitAmmoSeen.assign(1, 1);		// marks the loadout as given
		// Boosters are shared, so player 2's maximums are player 1's (the seat is new each level).
		m_damage.SetMaxHitPoints(LTMAX(m_damage.GetMaxHitPoints(), player1.m_damage.GetMaxHitPoints()));
		m_damage.SetMaxArmorPoints(LTMAX(m_damage.GetMaxArmorPoints(), player1.m_damage.GetMaxArmorPoints()));
		m_damage.SetHitPoints(m_damage.GetMaxHitPoints());
		SplitCopySlowMo(player1);
		SplitServerLog("seat2 max hp %.0f armor %.0f slowmo %.1f/%.1f, from player 1\n", m_damage.GetMaxHitPoints(),
			m_damage.GetMaxArmorPoints(), m_Inventory.GetSlowMoCharge(), m_Inventory.GetSlowMoMaxCharge());
		const uint32 nNumAmmo = g_pWeaponDB->GetNumAmmo();
		for (uint32 i = 0; i < nNumAmmo; ++i)
		{
			HAMMO hAmmo = g_pWeaponDB->GetAmmoRecord((uint8)i);
			if (hAmmo && from.GetAmmoCount(hAmmo) > 0)
				m_Arsenal.SetAmmo(hAmmo, from.GetAmmoCount(hAmmo));
		}
		const uint8 nWeapons = g_pWeaponDB->GetNumWeapons();
		for (uint8 i = 0; i < nWeapons; ++i)
		{
			HWEAPON hWeapon = g_pWeaponDB->GetWeaponRecord(i);
			if (!SplitIsGun(hWeapon) || !SplitHave(from, hWeapon) || !g_pWeaponDB->IsPlayerWeapon(hWeapon) ||
				SplitHave(m_Arsenal, hWeapon))
			{
				continue;
			}
			const bool bGot = m_Inventory.AcquireWeapon(hWeapon, NULL, 0, false);
			SplitServerLog("seat2 loadout %s %s\n", g_pWeaponDB->GetRecordName(hWeapon), bGot ? "copied" : "no slot");
		}
		if (CWeapon* pGun = from.GetCurWeapon())
		{
			if (SplitIsGun(pGun->GetWeaponRecord()) && SplitHave(m_Arsenal, pGun->GetWeaponRecord()))
				m_Arsenal.ChangeWeapon(pGun->GetWeaponRecord());
		}
	}

	char szTest[MAX_PATH];
	const bool bTestAllGuns = SplitTestEnv("FEAR_SPLIT_LOG", szTest, MAX_PATH) &&
		SplitTestEnv("FEAR_SPLIT_ALLGUNS", szTest, MAX_PATH);
	// Test runs with every gun also get grenades whenever they run out.
	for (uint8 i = 0; bTestAllGuns && i < g_pWeaponDB->GetNumPlayerGrenades(); ++i)
	{
		HWEAPON hGrenade = g_pWeaponDB->GetPlayerGrenade(i);
		HAMMO hAmmo = hGrenade ? g_pWeaponDB->GetRecordLink(
			g_pWeaponDB->GetWeaponData(hGrenade, !USE_AI_DATA), WDB_WEAPON_rAmmoName) : NULL;
		if (hAmmo && m_Arsenal.GetAmmoCount(hAmmo) <= 0)
		{
			m_Arsenal.AddAmmo(hAmmo, 3);
			SplitServerLog("seat2 test grenades %s count=%d\n", g_pWeaponDB->GetRecordName(hGrenade),
				m_Arsenal.GetAmmoCount(hAmmo));
		}
	}

	HWEAPON hFirstGun = NULL;
	const uint8 nNumWeapons = g_pWeaponDB->GetNumWeapons();
	m_nSplitGuns = 0;
	for (uint8 i = 0; i < nNumWeapons; ++i)
	{
		HWEAPON hWeapon = g_pWeaponDB->GetWeaponRecord(i);
		if (!SplitIsGun(hWeapon))
			continue;
		if (bTestAllGuns && !SplitHave(m_Arsenal, hWeapon))
		{
			// The guns a player can carry. The records also hold AI, turret and cutscene weapons.
			const char* const aGuns[] = { "Pistol", "Dual Pistols", "Submachinegun", "Assault Rifle", "Shotgun",
				"Semi-auto rifle", "Nail Gun", "Missile Launcher", "Cannon", "Plasma weapon", "Vulcan cannon" };
			bool bListed = false;
			for (uint32 n = 0; n < LTARRAYSIZE(aGuns); ++n)
				bListed |= LTStrIEquals(g_pWeaponDB->GetRecordName(hWeapon), aGuns[n]);
			HWEAPONDATA hData = g_pWeaponDB->GetWeaponData(hWeapon, !USE_AI_DATA);
			HAMMO hAmmo = g_pWeaponDB->GetRecordLink(hData, WDB_WEAPON_rAmmoName);
			if (bListed && hAmmo && !g_pWeaponDB->IsRestricted(hData))
			{
				m_Arsenal.SetAmmo(hAmmo);
				m_Arsenal.ObtainWeapon(hWeapon);
				SplitServerLog("seat2 arsenal gets %s\n", g_pWeaponDB->GetRecordName(hWeapon));
			}
		}
		if (SplitHave(m_Arsenal, hWeapon))
		{
			++m_nSplitGuns;
			if (!hFirstGun)
				hFirstGun = hWeapon;
		}
	}

	static uint8 s_nLoggedGuns = 0xFF;
	if (m_nSplitGuns != s_nLoggedGuns)
	{
		s_nLoggedGuns = m_nSplitGuns;
		char szGuns[512] = "";
		for (uint8 i = 0; i < nNumWeapons; ++i)
		{
			HWEAPON h = g_pWeaponDB->GetWeaponRecord(i);
			if (SplitIsGun(h) && SplitHave(m_Arsenal, h))
			{
				LTStrCat(szGuns, " ", LTARRAYSIZE(szGuns));
				LTStrCat(szGuns, g_pWeaponDB->GetRecordName(h), LTARRAYSIZE(szGuns));
			}
		}
		SplitServerLog("seat2 guns %d:%s\n", (int)m_nSplitGuns, szGuns);
	}

	// Keep a gun in hand while there is one (a swap or a pickup can leave none selected).
	HWEAPON hCur = m_Arsenal.GetCurWeaponRecord();
	const bool bGun = SplitIsGun(hCur) && SplitHave(m_Arsenal, hCur);
	if (hFirstGun && !bGun)
		m_Arsenal.ChangeWeapon(hFirstGun);
	else if (!hFirstGun && (bGun || !hCur))
		m_Arsenal.ChangeWeapon(g_pServerDB->GetPlayerDefaultWeapon());
}
void CPlayerObj::WriteSplitArsenal(ILTMessage_Write* pMsg)
{
	CWeapon* pWeapon = m_Arsenal.GetCurWeapon();
	HWEAPON hWeapon = pWeapon ? pWeapon->GetWeaponRecord() : NULL;
	HAMMO hAmmo = pWeapon ? pWeapon->GetAmmoRecord() : NULL;
	int32 nClip = 0, nTotal = 0;
	if (pWeapon)
	{
		nClip = pWeapon->GetAmmoInClip();
		nTotal = InfiniteAmmoForSeat(hWeapon) ? 99999 : m_Arsenal.GetAmmoCount(hAmmo);
	}
	pMsg->WriteDatabaseRecord(g_pLTDatabase, hWeapon);
	pMsg->WriteDatabaseRecord(g_pLTDatabase, hAmmo);
	pMsg->Writeint32(nClip);
	pMsg->Writeint32(nTotal);
	pMsg->Writeuint8(m_nSplitGuns);

	// How many of each grenade, in the order of the player grenade list.
	const uint8 nGrenades = g_pWeaponDB->GetNumPlayerGrenades();
	pMsg->Writeuint8(nGrenades);
	for (uint8 i = 0; i < nGrenades; ++i)
	{
		HWEAPON hGrenade = g_pWeaponDB->GetPlayerGrenade(i);
		HAMMO hAmmo = hGrenade ? g_pWeaponDB->GetRecordLink(
			g_pWeaponDB->GetWeaponData(hGrenade, !USE_AI_DATA), WDB_WEAPON_rAmmoName) : NULL;
		int32 nCount = hAmmo ? m_Arsenal.GetAmmoCount(hAmmo) : 0;
		if (hGrenade && InfiniteAmmoForSeat(hGrenade))
			nCount = 99;
		pMsg->Writeint16((int16)LTCLAMP(nCount, 0, 9999));
	}
}

bool CPlayerObj::InfiniteAmmoForSeat(HWEAPON hWeapon) const
{
	return g_pGameServerShell->IsInfiniteAmmo() ||
		g_pWeaponDB->GetBool(g_pWeaponDB->GetWeaponData(hWeapon, !USE_AI_DATA), WDB_WEAPON_bInfiniteAmmo);
}

void CPlayerObj::HandleSplitFire(ILTMessage_Read* pMsg)
{
	HWEAPON hWeapon = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetWeaponsCategory());
	HAMMO hAmmo = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetAmmoCategory());
	WeaponFireInfo info;
	info.vFirePos = pMsg->ReadLTVector();
	info.vPath = pMsg->ReadLTVector();
	info.nSeed = pMsg->Readuint8();
	info.nPerturbCount = pMsg->Readuint8();
	info.fPerturb = pMsg->Readuint8() / 255.0f;
	info.nFireTimestamp = pMsg->Readuint32();
	info.bLeftHandWeapon = pMsg->Readbool();

	if (m_damage.IsDead() || g_pGameServerShell->IsPaused() || !hWeapon)
		return;
	if (g_pWeaponDB->IsPlayerGrenade(hWeapon) || hWeapon == g_pWeaponDB->GetUnarmedRecord())
	{
		HandleSplitOffhand(hWeapon, hAmmo, info);
		return;
	}

	CWeapon* pWeapon = m_Arsenal.GetCurWeapon();
	if (!pWeapon || !SplitIsGun(hWeapon) || hWeapon != pWeapon->GetWeaponRecord())
		return;
	info.hFiredFrom = m_hObject;
	info.hFiringWeapon = pWeapon->GetModelObject();
	info.bAltFire = false;
	// The client can't look the weapon up by client ID for a player who hasn't got one.
	info.bSendWeaponRecord = true;
	info.bSendAmmoRecord = true;

	const int32 nClip = pWeapon->GetAmmoInClip();
	const WeaponState eState = pWeapon->Fire(info);
	SplitServerLog("seat2 server fire %s state=%d clip=%d->%d total=%d\n", g_pWeaponDB->GetRecordName(hWeapon),
		(int)eState, nClip, pWeapon->GetAmmoInClip(), m_Arsenal.GetAmmoCount(pWeapon->GetAmmoRecord()));
}

// A grenade or a blow: CPlayerObj::HandleWeaponFireMessage with a weapon record, which takes that
// weapon in hand for the one shot and goes back to the gun.
void CPlayerObj::HandleSplitOffhand(HWEAPON hWeapon, HAMMO hAmmo, WeaponFireInfo& info)
{
	const bool bGrenade = hWeapon != g_pWeaponDB->GetUnarmedRecord();
	HWEAPONDATA hData = g_pWeaponDB->GetWeaponData(hWeapon, !USE_AI_DATA);
	if (bGrenade)
	{
		hAmmo = g_pWeaponDB->GetRecordLink(hData, WDB_WEAPON_rAmmoName);	// a grenade has the one
		if (!hAmmo || (m_Arsenal.GetAmmoCount(hAmmo) <= 0 && !InfiniteAmmoForSeat(hWeapon)))
		{
			SplitServerLog("seat2 server no %s left\n", g_pWeaponDB->GetRecordName(hWeapon));
			return;
		}
		if (InfiniteAmmoForSeat(hWeapon) && m_Arsenal.GetAmmoCount(hAmmo) <= 0)
			m_Arsenal.AddAmmo(hAmmo, 1);
		// ChangeWeapon only takes a weapon the arsenal has. Player 1 gets that from the pickup,
		// player 2 carries grenades as ammo alone. No ammo, no message, no change of weapon here.
		if (!SplitHave(m_Arsenal, hWeapon))
			m_Arsenal.ObtainWeapon(hWeapon);
	}
	else
	{
		// Melee ammo isn't carried: the client sets 1000 before each blow, as here.
		if (!hAmmo || !g_pWeaponDB->GetAmmoData(hAmmo, !USE_AI_DATA))
			return;
		if (m_Arsenal.GetAmmoCount(hAmmo) < 1)
			m_Arsenal.AddAmmo(hAmmo, 1000);
	}

	CWeapon* pCur = m_Arsenal.GetCurWeapon();
	const HWEAPON hCurWeapon = pCur ? pCur->GetWeaponRecord() : NULL;
	const HAMMO hCurAmmo = pCur ? pCur->GetAmmoRecord() : NULL;
	const int32 nCurClip = pCur ? pCur->GetAmmoInClip() : 0;
	m_Arsenal.ChangeWeapon(hWeapon);
	CWeapon* pWeapon = m_Arsenal.GetCurWeapon();
	if (pWeapon && pWeapon->GetWeaponRecord() == hWeapon)
	{
		pWeapon->ReloadClip(false, 1, hAmmo);
		pWeapon->SetAmmo(hAmmo);
		info.hFiredFrom = m_hObject;
		info.hFiringWeapon = pWeapon->GetModelObject();
		info.bAltFire = false;
		info.bSendWeaponRecord = true;
		info.bSendAmmoRecord = true;
		const int32 nBefore = m_Arsenal.GetAmmoCount(hAmmo);
		const WeaponState eState = pWeapon->Fire(info);
		SplitServerLog("seat2 server %s %s ammo=%s state=%d count=%d->%d\n", bGrenade ? "throw" : "melee",
			g_pWeaponDB->GetRecordName(hWeapon), g_pWeaponDB->GetRecordName(hAmmo), (int)eState, nBefore,
			m_Arsenal.GetAmmoCount(hAmmo));
	}
	else
		SplitServerLog("seat2 server can't take %s in hand\n", g_pWeaponDB->GetRecordName(hWeapon));
	if (hCurWeapon)
	{
		m_Arsenal.ChangeWeapon(hCurWeapon, hCurAmmo);
		if (CWeapon* pBack = m_Arsenal.GetCurWeapon())
		{
			if (pBack->GetAmmoInClip() != nCurClip)
				SplitServerLog("seat2 server clip %d after offhand, was %d\n", pBack->GetAmmoInClip(), nCurClip);
		}
	}
	else
		m_Arsenal.DeselectCurWeapon();
}

// Player 2's Use button: CGameServerShell::HandlePickupItemActivate for a pickup (swap when the
// slots are full), otherwise the ACTIVATE message CPlayerObj::DoActivate sends.
void CPlayerObj::HandleSplitActivate(ILTMessage_Read* pMsg)
{
	HOBJECT hTarget = pMsg->ReadObject();
	const bool bPickup = pMsg->Readbool();
	pMsg->Readbool();		// the client's CPickupItemFX::IsMustSwap looks at player 1's slots
	if (!hTarget || !IsAlive() || g_pGameServerShell->IsPaused())
		return;
	// The same rule with player 2's: a weapon that needs a slot, all slots full, and not one
	// player 2 has (or has the dual version of).
	bool bSwap = false;
	if (WeaponItem* pItem = bPickup ? dynamic_cast<WeaponItem*>(g_pLTServer->HandleToObject(hTarget)) : NULL)
	{
		HWEAPON hWeapon = pItem->GetWeaponRecord();
		HWEAPONDATA hData = hWeapon ? g_pWeaponDB->GetWeaponData(hWeapon, !USE_AI_DATA) : NULL;
		if (hData && g_pWeaponDB->GetBool(hData, WDB_WEAPON_bTakesInventorySlot))
		{
			uint32 nHeld = 0;
			for (uint8 i = 0; i < g_pWeaponDB->GetNumWeapons(); ++i)
			{
				HWEAPON h = g_pWeaponDB->GetWeaponRecord(i);
				if (h && h != g_pWeaponDB->GetUnarmedRecord() && SplitHave(m_Arsenal, h) &&
					g_pWeaponDB->GetBool(g_pWeaponDB->GetWeaponData(h, !USE_AI_DATA), WDB_WEAPON_bTakesInventorySlot))
				{
					++nHeld;
				}
			}
			HWEAPON hDual = g_pWeaponDB->GetRecordLink(hData, WDB_WEAPON_rDualWeapon);
			bSwap = nHeld >= g_pWeaponDB->GetWeaponCapacity() && !SplitHave(m_Arsenal, hWeapon) &&
				!(hDual && SplitHave(m_Arsenal, hDual));
			SplitServerLog("seat2 use weapon %s slots=%u/%u swap=%d\n", g_pWeaponDB->GetRecordName(hWeapon),
				nHeld, (uint32)g_pWeaponDB->GetWeaponCapacity(), bSwap ? 1 : 0);
		}
	}
	LTVector vTarget, vEye = m_tfTrueCameraView.m_vPos;
	g_pLTServer->GetObjectPos(hTarget, &vTarget);
	if (vTarget.Dist(vEye) > 300.0f)		// the client chose it within reach: a stale message
		return;
	char szName[64] = "?";
	g_pLTServer->GetObjectName(hTarget, szName, LTARRAYSIZE(szName));
	ILTBaseClass* pTarget = g_pLTServer->HandleToObject(hTarget);
	if (bPickup && bSwap)
	{
		LTRigidTransform tPickup;
		g_pLTServer->GetObjectTransform(hTarget, &tPickup);
		const bool bDone = m_Inventory.WeaponSwap(hTarget, tPickup);
		SplitServerLog("seat2 use swap %s %s now=%s\n", szName, bDone ? "done" : "refused",
			g_pWeaponDB->GetRecordName(m_Arsenal.GetCurWeaponRecord()));
	}
	else if (pTarget)
	{
		g_pCmdMgr->QueueMessage(this, pTarget, "ACTIVATE");
		SplitServerLog("seat2 use %s %s\n", bPickup ? "pickup" : "object", szName);
	}
}

// Gear player 2 walks past: everything, while player 2 can't be hurt (it would be wasted on them).
// Boosters are taken by either player and shared (CPlayerObj::SplitShareBooster).
bool SplitRefusesGear(CPlayerObj* pPlayer, HRECORD hGear)
{
	if (!pPlayer || !pPlayer->IsSplitSeat() || !hGear)
		return false;
	return !pPlayer->GetDestructible()->GetCanDamage();
}

// Boosters boost both players (owner's request). Called after either player picked one up: the
// partner uses the same gear through the stock CPlayerInventory::UseGear. Max health and armor go up
// for both; slow-mo is one meter on player 1's inventory (the one RB drives), so a slow-mo booster
// player 2 finds goes to player 1.
bool g_bSplitSharingGear = false;

void CPlayerObj::SplitShareBooster(CPlayerObj* pFrom, HRECORD hGear)
{
	if (!pFrom || !hGear || IsMultiplayerGameServer())
		return;
	const bool bBooster = g_pWeaponDB->GetFloat(hGear, WDB_GEAR_fHealthMax) > 0.0f ||
		g_pWeaponDB->GetFloat(hGear, WDB_GEAR_fArmorMax) > 0.0f ||
		g_pWeaponDB->GetFloat(hGear, WDB_GEAR_fSlowMoMaxBonus) > 0.0f;
	// Counted gear (medkits) is kept to use later: that one stays with whoever picked it up.
	if (!bBooster || g_pWeaponDB->GetInt32(hGear, WDB_GEAR_nMaxAmount) != 0)
		return;
	CPlayerObj* pTo = NULL;
	if (pFrom->IsSplitSeat())
	{
		for (PlayerObjList::const_iterator it = m_lstPlayerObjs.begin(); it != m_lstPlayerObjs.end(); ++it)
		{
			if ((*it)->GetClient())
				pTo = *it;
		}
	}
	else
		pTo = FindSplitSeat();
	if (!pTo || pTo == pFrom)
		return;
	const float fMax = pTo->m_damage.GetMaxHitPoints(), fMaxArmor = pTo->m_damage.GetMaxArmorPoints();
	SplitServerLog("booster %s: %s slowmo max before %.1f\n", g_pWeaponDB->GetRecordName(hGear),
		pTo->IsSplitSeat() ? "player2" : "player1", pTo->m_Inventory.GetSlowMoMaxCharge());
	g_bSplitSharingGear = true;
	const bool bUsed = pTo->m_Inventory.UseGear(hGear, pTo->GetClient() != NULL);
	g_bSplitSharingGear = false;
	SplitServerLog("booster %s from %s shared with %s: %s max hp %.0f->%.0f armor %.0f->%.0f slowmo max %.1f"
		" (picker now max hp %.0f armor %.0f)\n",
		g_pWeaponDB->GetRecordName(hGear), pFrom->IsSplitSeat() ? "player2" : "player1",
		pTo->IsSplitSeat() ? "player2" : "player1", bUsed ? "used" : "not used", fMax, pTo->m_damage.GetMaxHitPoints(),
		fMaxArmor, pTo->m_damage.GetMaxArmorPoints(), pTo->m_Inventory.GetSlowMoMaxCharge(),
		pFrom->m_damage.GetMaxHitPoints(), pFrom->m_damage.GetMaxArmorPoints());
}

// Test runs: what player 2 picked up, from CPlayerInventory::HandlePickupMsg.
void SplitLogPickup(CPlayerObj* pPlayer, uint32 nMsg, bool bPickedUp, HOBJECT hItem)
{
	if (!pPlayer || !pPlayer->IsSplitSeat())
		return;
	char szName[64] = "?";
	if (hItem)
		g_pLTServer->GetObjectName(hItem, szName, LTARRAYSIZE(szName));
	SplitServerLog("seat2 pickup %s msg=%u %s\n", szName, nMsg, bPickedUp ? "taken" : "refused");
}

void CPlayerObj::HandleSplitReload()
{
	if (CWeapon* pWeapon = m_Arsenal.GetCurWeapon())
		pWeapon->ReloadClip(true);
}

void CPlayerObj::HandleSplitNextWeapon()
{
	const uint32 nCount = g_pWeaponDB->GetNumWeapons();
	HWEAPON hCur = m_Arsenal.GetCurWeaponRecord();
	const uint32 nFrom = hCur ? g_pWeaponDB->GetRecordIndex(hCur) : 0;
	for (uint32 i = 1; i < nCount; ++i)
	{
		HWEAPON hNext = g_pWeaponDB->GetWeaponRecord((uint8)((nFrom + i) % nCount));
		if (SplitIsGun(hNext) && SplitHave(m_Arsenal, hNext))
		{
			m_Arsenal.ChangeWeapon(hNext);
			SplitServerLog("seat2 weapon %s\n", g_pWeaponDB->GetRecordName(hNext));
			return;
		}
	}
}

void SplitLogHit(HOBJECT hDamager, const char* pszWho, float fDamage, float fHitPoints)
{
	if (!hDamager || !IsPlayer(hDamager))
		return;
	const CPlayerObj* pBy = (const CPlayerObj*)g_pLTServer->HandleToObject(hDamager);
	if (pBy && pBy->IsSplitSeat())
		SplitServerLog("seat2 hit %s damage=%.1f hp=%.1f\n", pszWho, fDamage, fHitPoints);
}

// No friendly fire between the two players: they share every doorway and corridor.
bool CPlayerObj::IsSplitPartner(HOBJECT hDamager) const
{
	if (IsMultiplayerGameServer() || !hDamager || hDamager == m_hObject || !IsPlayer(hDamager))
		return false;
	const CPlayerObj* pOther = (const CPlayerObj*)g_pLTServer->HandleToObject(hDamager);
	if (!pOther || !(m_nSplitSeat || pOther->m_nSplitSeat))
		return false;
	SplitServerLog("friendly fire blocked on %s\n", m_nSplitSeat ? "player 2" : "player 1");
	return true;
}
