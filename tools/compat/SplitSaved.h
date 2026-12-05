// Player 2's state in a save or across a level change (milestone 5). Included by PlayerObj.h.
//
// The seat has no client, so the stock save leaves it out (ServerSaveLoadMgr only saves players with
// one) and it is created anew after every load and level change. Player 1's own save data carries
// this record at its end, so it goes wherever player 1 goes: saved games and level transitions.
#pragma once

struct SplitSaved
{
	enum { kMaxWeapons = 32, kMaxAmmo = 64, kMaxGear = 64 };
	bool bValid;
	float fHealth, fArmor, fMaxHealth, fMaxArmor;
	float fSlowMo, fSlowMoMax;
	HRECORD hCurWeapon;
	uint8 nWeapons, nAmmo, nGear;
	HRECORD aWeapons[kMaxWeapons];
	HRECORD aAmmo[kMaxAmmo];
	int32 aAmmoCount[kMaxAmmo];
	HRECORD aGear[kMaxGear];
	uint8 aGearCount[kMaxGear];

	SplitSaved() { Clear(); }
	void Clear() { memset(this, 0, sizeof(*this)); }
};
