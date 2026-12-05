// Player 2's numbers for the stock HUD items. While g_pSplitStats is set (player 2's HUD items update
// and draw, SplitHUD.inl), CPlayerStats' getters and the HUD's clip and weapon checks answer from
// here instead of from player 1.
#pragma once

class Flashlight;

struct SplitStats
{
	uint32 nHealth, nMaxHealth, nArmor, nMaxArmor;
	HRECORD hWeapon, hAmmo;
	uint32 nAmmoTotal;
	int32 nClip;
	HRECORD hGrenade, hGrenadeAmmo;
	uint32 nGrenades;
	HRECORD hMedkit;
	uint8 nMedkits;
	bool bWeaponReady;		// not putting the gun away or between weapons
	float fSlowMoCur, fSlowMoMin, fSlowMoMax, fSlowMoRecharge;	// player 2's own meter
	Flashlight* pFlashlight;		// player 2's own flashlight and battery
	float fFlashCharge, fFlashMax;

	uint32 AmmoCount(HRECORD h) const
	{
		if (!h)
			return 0;
		if (h == hAmmo)
			return nAmmoTotal;
		if (h == hGrenadeAmmo)
			return nGrenades;
		return 0;
	}
	uint8 GearCount(HRECORD h) const { return (h && h == hMedkit) ? nMedkits : 0; }
};

extern const SplitStats* g_pSplitStats;
