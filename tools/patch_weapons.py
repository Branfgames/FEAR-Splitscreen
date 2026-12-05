"""Wire player 2's weapons into the game code. Usage: python -I patch_weapons.py <source tree>

Run after patch_seat.py.
"""
import os
import re
import sys

S = 'Game/ObjectDLL/'
C = 'Game/ClientShellDLL/'
root = sys.argv[1]


def load(rel):
    with open(os.path.join(root, rel), 'rb') as f:
        data = f.read()
    return data.decode('latin-1').replace('\r\n', '\n'), b'\r\n' in data


def save(rel, text, crlf):
    if crlf:
        text = text.replace('\n', '\r\n')
    with open(os.path.join(root, rel), 'wb') as f:
        f.write(text.encode('latin-1'))


# (file, old, new, how often it must match)
EDITS = [
    (S + 'PlayerObj.h',
     '\tuint8 m_nSplitMoveCode;\n',
     '\tuint8 m_nSplitMoveCode;\n'
     '\tuint8 m_nSplitGuns;\n'
     '\tstd::vector<int32> m_aSplitAmmoSeen;\n'
     '\tvoid UpdateSplitArsenal(CPlayerObj& player1);\n'
     '\tvoid WriteSplitArsenal(ILTMessage_Write *pMsg);\n'
     '\tbool InfiniteAmmoForSeat(HWEAPON hWeapon) const;\n'
     '\tvoid HandleSplitFire(ILTMessage_Read *pMsg);\n'
     '\tvoid HandleSplitOffhand(HWEAPON hWeapon, HAMMO hAmmo, struct WeaponFireInfo& info);\n'
     '\tvoid HandleSplitActivate(ILTMessage_Read *pMsg);\n'
     '\tbool m_bSplitDowned;\n'
     '\tfloat m_fSplitDownTime;\n'
     '\tvoid SplitRevive(float fHealth);\n'
     '\tvoid UpdateSplitDown(CPlayerObj& player1);\n'
     '\tvoid HandleSplitRevive(CPlayerObj& reviver);\n'
     '\tvoid HandleSplitGear(ILTMessage_Read *pMsg);\n'
     '\tvoid SplitTestHurt(float fAmount);\n'
     '\tvoid SplitLogThreat(CPlayerObj& player1);\n'
     '\tvoid WriteSplitHealth(ILTMessage_Write *pMsg, CPlayerObj& player1);\n'
     '\tvoid HandleSplitReload();\n'
     '\tvoid HandleSplitNextWeapon();\n'
     '\tbool IsSplitPartner(HOBJECT hDamager) const;\n', 1),
    (S + 'PlayerObj.cpp',
     '\tm_nSplitMoveCode = 0;\n',
     '\tm_nSplitMoveCode = 0;\n\tm_nSplitGuns = 0;\n\tm_bSplitDowned = false;\n\tm_fSplitDownTime = 0.0f;\n', 1),
    (S + 'PlayerObj.cpp',
     '\t//Stamina skill reduces duration of progressive damage in a single player game\n',
     '\tif( IsSplitPartner( pDamageStruct->hDamager ))\n'
     '\t\treturn false;\n\n'
     '\t//Stamina skill reduces duration of progressive damage in a single player game\n', 1),

    # Effects and sounds must not credit a player without a client ID to a client.
    (S + 'Projectile.cpp',
     '\t\tif (pPlayer)\n\t\t{\n\t\t\tfxStruct.nShooterId =',
     '\t\tif (pPlayer && pPlayer->GetClient())\n\t\t{\n\t\t\tfxStruct.nShooterId =', 2),
    (S + 'Projectile.cpp',
     '\t\tif (pPlayer)\n\t\t{\n\t\t\tnShooterId =',
     '\t\tif (pPlayer && pPlayer->GetClient())\n\t\t{\n\t\t\tnShooterId =', 1),
    (S + 'Projectile.cpp',
     '\tbool bSendClientID = IsPlayer( fxStruct.hFiredFrom );',
     '\tbool bSendClientID = IsPlayer( fxStruct.hFiredFrom ) &&\n'
     '\t\t((CPlayerObj*)g_pLTServer->HandleToObject( fxStruct.hFiredFrom ))->GetClient( );', 1),
    (S + 'ClientWeaponSFX.cpp',
     '\tbool bSendClientID = IsPlayer( theStruct.hFiredFrom );',
     '\tbool bSendClientID = IsPlayer( theStruct.hFiredFrom ) &&\n'
     '\t\t((CPlayerObj*)g_pLTServer->HandleToObject( theStruct.hFiredFrom ))->GetClient( );', 1),
    (S + 'ClientWeaponSFX.cpp',
     '#include "WorldModel.h"',
     '#include "WorldModel.h"\n#include "PlayerObj.h"', 1),

    # Test runs: proof that player 2's shots hurt, and are credited to player 2.
    (S + 'AI.cpp',
     'void CAI::HandleDamage(const DamageStruct& damage)\n{\n',
     'void SplitLogHit(HOBJECT hDamager, const char* pszWho, float fDamage, float fHitPoints);\n'
     'void CAI::HandleDamage(const DamageStruct& damage)\n{\n'
     '\t{\n'
     '\t\tchar szWho[64] = "?";\n'
     '\t\tg_pLTServer->GetObjectName(m_hObject, szWho, sizeof(szWho));\n'
     '\t\tSplitLogHit(damage.hDamager, szWho, damage.fDamage, GetDestructible()->GetHitPoints());\n'
     '\t}\n', 1),

    # Gear player 2 leaves for player 1 (SplitRefusesGear).
    (S + 'PlayerInventory.cpp',
     'HGEAR hGear = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetGearCategory() );\n'
     '\tif (!hGear)\n\t\treturn false;\n',
     'HGEAR hGear = pMsg->ReadDatabaseRecord(g_pLTDatabase, g_pWeaponDB->GetGearCategory() );\n'
     '\tif (!hGear)\n\t\treturn false;\n'
     '\tif (SplitRefusesGear( m_pPlayer, hGear ))\n\t\treturn false;\n', 1),

    # Player 2 down: not alive for game logic, but never "dead" to the clients (no ragdoll,
    # death materials or corpse fade, none of which a revive could undo).
    (S + 'PlayerObj.h',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n'
     '\tbool SplitWouldHoldDeath();\t// down instead of dead (SplitDownServer.inl)\n'
     '\tbool SplitHoldDeath();\n'
     '\tstatic void SplitShareBooster(CPlayerObj* pFrom, HRECORD hGear);\n', 1),
    (S + 'PlayerObj.h',
     'virtual bool IsAlive() const { return ( GetPlayerState( ) == ePlayerState_Alive ); }',
     'virtual bool IsAlive() const { return ( GetPlayerState( ) == ePlayerState_Alive ) && !m_bSplitDowned; }', 1),
    (S + 'Character.cpp',
     '\tm_cs.bIsDead					= m_damage.IsDead();\n',
     '\tm_cs.bIsDead					= m_damage.IsDead() &&\n'
     '\t\t!( IsPlayer( m_hObject ) && ((CPlayerObj*)this)->SplitWouldHoldDeath( ));\n', 1),
    # A downed player 1 can't use doors or switches either.
    (S + 'PlayerObj.cpp',
     'bool CPlayerObj::DoActivate(CActivationData* pData)\n{\n\tif (GetPlayerState( ) != ePlayerState_Alive) return false;',
     'bool CPlayerObj::DoActivate(CActivationData* pData)\n{\n'
     '\tif (GetPlayerState( ) != ePlayerState_Alive || m_bSplitDowned) return false;', 1),

    # ...and no death animation or server ragdoll either: the ragdoll would own the object's position
    # after a revive.
    (S + 'Character.cpp',
     '\tif( m_damage.IsDead() )\n\t{\n\t\tSetDeathAnimation( true );\n\t\treturn;\n\t}\n',
     '\tif( m_damage.IsDead() && !( IsPlayer( m_hObject ) && ((CPlayerObj*)this)->SplitHoldDeath( )))\n'
     '\t{\n\t\tSetDeathAnimation( true );\n\t\treturn;\n\t}\n', 1),

    # Boosters boost both players (owner's request): whoever picks one up, the partner gets it too.
    # Stock skips the max health and max armor boosts for a player without a client: not any more
    # (its client messages are already guarded by SplitSendToPlayer).
    (S + 'PlayerInventory.cpp',
     'fMaxBonus > 0.0f && m_pPlayer->GetClient( ) && fCurrentMax < fAbsoluteMax',
     'fMaxBonus > 0.0f && fCurrentMax < fAbsoluteMax', 2),
    (S + 'PlayerInventory.cpp',
     '\tif (bAdded)\n\t{\n\t\tCAutoMessage cMsg;\n\t\tcMsg.Writeuint32(MID_PICKEDUP);',
     '\tif (bAdded)\n\t{\n\t\tCPlayerObj::SplitShareBooster( m_pPlayer, hGear );\n'
     '\t\tCAutoMessage cMsg;\n\t\tcMsg.Writeuint32(MID_PICKEDUP);', 1),
    # A booster shared with a downed partner still raises their maximum.
    (S + 'PlayerInventory.cpp',
     'bool CPlayerInventory::UseGear(HGEAR hGear, bool bNotifyClient /* = true */)\n{\n\tif (!m_pPlayer->IsAlive())\n\t\treturn false;\n',
     'extern bool g_bSplitSharingGear;\n'
     'bool CPlayerInventory::UseGear(HGEAR hGear, bool bNotifyClient /* = true */)\n{\n'
     '\tif (!m_pPlayer->IsAlive() && !g_bSplitSharingGear)\n\t\treturn false;\n', 1),
    (S + 'PlayerInventory.cpp',
     '\tif( !m_pPlayer->IsAlive() )\n\t\treturn false;\n',
     '\tif( !m_pPlayer->IsAlive() && !g_bSplitSharingGear )\n\t\treturn false;\n', 1),
    # Test runs: what player 2 picked up.
    (S + 'PlayerInventory.cpp',
     '\n\tdefault : break;\n\t}\n\n\tif (!bPickedUp)\n',
     '\n\tdefault : break;\n\t}\n\n'
     '\tSplitLogPickup( m_pPlayer, messageID, bPickedUp, hSender );\n'
     '\tif (!bPickedUp)\n', 1),
    (S + 'PlayerInventory.cpp',
     'uint32 CPlayerInventory::HandlePickupMsg(HOBJECT hSender, ILTMessage_Read *pMsg)\n',
     'void SplitLogPickup(CPlayerObj* pPlayer, uint32 nMsg, bool bPickedUp, HOBJECT hItem);\n'
     'bool SplitRefusesGear(CPlayerObj* pPlayer, HRECORD hGear);\n'
     'uint32 CPlayerInventory::HandlePickupMsg(HOBJECT hSender, ILTMessage_Read *pMsg)\n', 1),

    (C + 'GameClientShell.cpp',
     '\t// give the client weapon mgr first shot at it\n',
     '\tif( SplitSeats::OnModelKey( hObj, hTrackerID, pArgs ))\n'
     '\t\treturn;\n\n'
     '\t// give the client weapon mgr first shot at it\n', 1),
]

if 'UpdateSplitArsenal' in load(S + 'PlayerObj.h')[0]:
    print('already patched')
    raise SystemExit(0)

files = {}
for rel, old, new, count in EDITS:
    text, crlf = files.get(rel) or load(rel)
    if text.count(old) != count:
        raise SystemExit('%s: %d matches, want %d, for %r' % (rel, text.count(old), count, old[:80]))
    files[rel] = (text.replace(old, new), crlf)
for rel, (text, crlf) in files.items():
    save(rel, text, crlf)
print('weapons patched')
