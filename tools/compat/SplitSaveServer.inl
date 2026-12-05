// Player 2 in saved games and across level changes (milestone 5). Included by SplitSeatServer.inl.
//
// Player 1's CPlayerObj::Save writes player 2's record at its very end; Load reads it back onto player
// 1 (m_SplitSaved) and the seat, created again a moment later, takes it instead of a copy of player
// 1's loadout. A save without the record (stock, or older builds of the mod) loads as before: player
// 2 starts with a copy of player 1's loadout. Owner's rule: player 2 keeps what player 1 keeps.

namespace
{
	const uint32 kSplitSavedMagic = 0x324C5053;		// "SPL2"
	const uint8 kSplitSavedVersion = 1;
}

// The seat's state now. Down counts as revived at half health, as a revive would leave them.
void CPlayerObj::SplitCaptureSaved(SplitSaved& out)
{
	out.Clear();
	out.bValid = true;
	out.fMaxHealth = m_damage.GetMaxHitPoints();
	out.fMaxArmor = m_damage.GetMaxArmorPoints();
	out.fHealth = m_bSplitDowned ? out.fMaxHealth * 0.5f : m_damage.GetHitPoints();
	out.fArmor = m_damage.GetArmorPoints();
	out.fSlowMo = m_Inventory.GetSlowMoCharge();
	out.fSlowMoMax = m_Inventory.GetSlowMoMaxCharge();
	out.hCurWeapon = m_Arsenal.GetCurWeaponRecord();

	const uint8 nWeapons = g_pWeaponDB->GetNumWeapons();
	for (uint8 i = 0; i < nWeapons && out.nWeapons < SplitSaved::kMaxWeapons; ++i)
	{
		HWEAPON hWeapon = g_pWeaponDB->GetWeaponRecord(i);
		if (SplitIsGun(hWeapon) && SplitHave(m_Arsenal, hWeapon))
			out.aWeapons[out.nWeapons++] = hWeapon;
	}
	const uint8 nAmmo = g_pWeaponDB->GetNumAmmo();
	for (uint8 i = 0; i < nAmmo && out.nAmmo < SplitSaved::kMaxAmmo; ++i)
	{
		HAMMO hAmmo = g_pWeaponDB->GetAmmoRecord(i);
		const int32 nCount = hAmmo ? m_Arsenal.GetAmmoCount(hAmmo) : 0;
		if (nCount > 0)
		{
			out.aAmmo[out.nAmmo] = hAmmo;
			out.aAmmoCount[out.nAmmo++] = nCount;
		}
	}
	const uint8 nGear = g_pWeaponDB->GetNumGear();
	for (uint8 i = 0; i < nGear && out.nGear < SplitSaved::kMaxGear; ++i)
	{
		HGEAR hGear = g_pWeaponDB->GetGearRecord(i);
		const uint16 nCount = hGear ? m_Inventory.GetGearCount(hGear) : 0;
		// Only gear carried to use later (medkits). Boosters were used when taken: the maximums hold them.
		if (nCount > 0 && g_pWeaponDB->GetInt32(hGear, WDB_GEAR_nMaxAmount) != 0)
		{
			out.aGear[out.nGear] = hGear;
			out.aGearCount[out.nGear++] = (uint8)LTMIN(nCount, 255);
		}
	}
}

// End of player 1's Save.
void CPlayerObj::SplitWriteSaved(ILTMessage_Write* pMsg)
{
	if (m_nSplitSeat || IsMultiplayerGameServer())
		return;
	char szTest[MAX_PATH];
	if (SplitTestEnv("FEAR_SPLIT_LOG", szTest, MAX_PATH) &&
		SplitTestEnv("FEAR_SPLIT_OLDSAVE", szTest, MAX_PATH))
	{
		SplitServerLog("save: test, written as an older build would (no player 2 record)\n");
		return;
	}
	SplitSaved now;
	const SplitSaved* pRec = &m_SplitSaved;		// player 2 not in the game (yet): keep what we had
	if (CPlayerObj* pSeat = FindSplitSeat())
	{
		pSeat->SplitCaptureSaved(now);
		pRec = &now;
	}
	pMsg->Writeuint32(kSplitSavedMagic);
	pMsg->Writeuint8(kSplitSavedVersion);
	pMsg->Writebool(pRec->bValid);
	if (!pRec->bValid)
	{
		SplitServerLog("save: no player 2 record\n");
		return;
	}
	pMsg->Writefloat(pRec->fHealth);
	pMsg->Writefloat(pRec->fArmor);
	pMsg->Writefloat(pRec->fMaxHealth);
	pMsg->Writefloat(pRec->fMaxArmor);
	pMsg->Writefloat(pRec->fSlowMo);
	pMsg->Writefloat(pRec->fSlowMoMax);
	pMsg->WriteDatabaseRecord(g_pLTDatabase, pRec->hCurWeapon);
	pMsg->Writeuint8(pRec->nWeapons);
	for (uint8 i = 0; i < pRec->nWeapons; ++i)
		pMsg->WriteDatabaseRecord(g_pLTDatabase, pRec->aWeapons[i]);
	pMsg->Writeuint8(pRec->nAmmo);
	for (uint8 i = 0; i < pRec->nAmmo; ++i)
	{
		pMsg->WriteDatabaseRecord(g_pLTDatabase, pRec->aAmmo[i]);
		pMsg->Writeint32(pRec->aAmmoCount[i]);
	}
	pMsg->Writeuint8(pRec->nGear);
	for (uint8 i = 0; i < pRec->nGear; ++i)
	{
		pMsg->WriteDatabaseRecord(g_pLTDatabase, pRec->aGear[i]);
		pMsg->Writeuint8(pRec->aGearCount[i]);
	}
	SplitServerLog("save: player 2 hp=%.0f/%.0f armor=%.0f/%.0f slowmo=%.1f/%.1f guns=%u ammo=%u gear=%u hand=%s\n",
		pRec->fHealth, pRec->fMaxHealth, pRec->fArmor, pRec->fMaxArmor, pRec->fSlowMo, pRec->fSlowMoMax,
		(uint32)pRec->nWeapons, (uint32)pRec->nAmmo, (uint32)pRec->nGear,
		pRec->hCurWeapon ? g_pWeaponDB->GetRecordName(pRec->hCurWeapon) : "none");
}

// End of player 1's Load.
void CPlayerObj::SplitReadSaved(ILTMessage_Read* pMsg)
{
	m_SplitSaved.Clear();
	if (m_nSplitSeat || IsMultiplayerGameServer())
		return;
	if (pMsg->TellEnd() < 32 + 8 + 1 || pMsg->PeekBits(32) != kSplitSavedMagic)
	{
		SplitServerLog("load: no player 2 record (older save)\n");
		return;
	}
	pMsg->Readuint32();
	const uint8 nVersion = pMsg->Readuint8();
	if (nVersion != kSplitSavedVersion || !pMsg->Readbool())
	{
		SplitServerLog("load: player 2 record empty or version %u\n", (uint32)nVersion);
		return;
	}
	SplitSaved& r = m_SplitSaved;
	r.fHealth = pMsg->Readfloat();
	r.fArmor = pMsg->Readfloat();
	r.fMaxHealth = pMsg->Readfloat();
	r.fMaxArmor = pMsg->Readfloat();
	r.fSlowMo = pMsg->Readfloat();
	r.fSlowMoMax = pMsg->Readfloat();
	r.hCurWeapon = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetWeaponsCategory());
	const uint8 nWeapons = pMsg->Readuint8();
	for (uint8 i = 0; i < nWeapons; ++i)
	{
		HRECORD h = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetWeaponsCategory());
		if (h && r.nWeapons < SplitSaved::kMaxWeapons)
			r.aWeapons[r.nWeapons++] = h;
	}
	const uint8 nAmmo = pMsg->Readuint8();
	for (uint8 i = 0; i < nAmmo; ++i)
	{
		HRECORD h = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetAmmoCategory());
		const int32 n = pMsg->Readint32();
		if (h && r.nAmmo < SplitSaved::kMaxAmmo)
		{
			r.aAmmo[r.nAmmo] = h;
			r.aAmmoCount[r.nAmmo++] = n;
		}
	}
	const uint8 nGear = pMsg->Readuint8();
	for (uint8 i = 0; i < nGear; ++i)
	{
		HRECORD h = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetGearCategory());
		const uint8 n = pMsg->Readuint8();
		if (h && r.nGear < SplitSaved::kMaxGear)
		{
			r.aGear[r.nGear] = h;
			r.aGearCount[r.nGear++] = n;
		}
	}
	r.bValid = r.fMaxHealth > 0.0f;
	SplitServerLog("load: player 2 hp=%.0f/%.0f armor=%.0f/%.0f slowmo=%.1f/%.1f guns=%u ammo=%u gear=%u\n",
		r.fHealth, r.fMaxHealth, r.fArmor, r.fMaxArmor, r.fSlowMo, r.fSlowMoMax, (uint32)r.nWeapons,
		(uint32)r.nAmmo, (uint32)r.nGear);
}

// The new seat takes player 1's record, once. False: none, copy player 1's loadout as before.
bool CPlayerObj::SplitApplySaved(CPlayerObj& player1)
{
	SplitSaved& r = player1.m_SplitSaved;
	if (!r.bValid)
		return false;
	m_damage.SetMaxHitPoints(r.fMaxHealth);
	m_damage.SetMaxArmorPoints(r.fMaxArmor);
	m_damage.SetHitPoints(LTCLAMP(r.fHealth, 1.0f, r.fMaxHealth));
	m_damage.SetArmorPoints(LTCLAMP(r.fArmor, 0.0f, r.fMaxArmor));
	m_Inventory.SplitSetSlowMoMax(r.fSlowMoMax);
	m_Inventory.SetSlowMoCharge(LTCLAMP(r.fSlowMo, 0.0f, r.fSlowMoMax));
	for (uint8 i = 0; i < r.nAmmo; ++i)
		m_Arsenal.SetAmmo(r.aAmmo[i], r.aAmmoCount[i]);
	for (uint8 i = 0; i < r.nWeapons; ++i)
	{
		if (!SplitHave(m_Arsenal, r.aWeapons[i]))
			m_Inventory.AcquireWeapon(r.aWeapons[i], NULL, 0, false);
	}
	for (uint8 i = 0; i < r.nAmmo; ++i)		// exactly what was saved, whatever acquiring added
		m_Arsenal.SetAmmo(r.aAmmo[i], r.aAmmoCount[i]);
	for (uint8 i = 0; i < r.nGear; ++i)
		m_Inventory.AcquireGear(r.aGear[i], r.aGearCount[i]);
	if (r.hCurWeapon && SplitHave(m_Arsenal, r.hCurWeapon))
		m_Arsenal.ChangeWeapon(r.hCurWeapon);
	SplitServerLog("seat2 restored: hp=%.0f/%.0f armor=%.0f/%.0f slowmo=%.1f/%.1f guns=%u ammo=%u gear=%u hand=%s\n",
		m_damage.GetHitPoints(), m_damage.GetMaxHitPoints(), m_damage.GetArmorPoints(), m_damage.GetMaxArmorPoints(),
		m_Inventory.GetSlowMoCharge(), m_Inventory.GetSlowMoMaxCharge(), (uint32)r.nWeapons, (uint32)r.nAmmo,
		(uint32)r.nGear, g_pWeaponDB->GetRecordName(m_Arsenal.GetCurWeaponRecord()));
	r.Clear();
	return true;
}
