"""Player 2 in saved games and level changes. Usage: python -I patch_save.py <source tree>

The seat has no client, so the stock save skips it. Player 1's Save/Load carry its record at their
very end (SplitSaveServer.inl); Load accepts saves without it.
"""
import os
import sys

S = 'Game/ObjectDLL/'
EDITS = [
    (S + 'PlayerObj.h',
     '\nclass CPlayerObj : public CCharacter\n',
     '\n#include "SplitSaved.h"\n\nclass CPlayerObj : public CCharacter\n', 1),
    (S + 'PlayerObj.h',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n'
     '\tSplitSaved m_SplitSaved;\t// player 2 in saves and level changes (SplitSaveServer.inl)\n'
     '\tvoid SplitCaptureSaved(SplitSaved& out);\n'
     '\tvoid SplitWriteSaved(ILTMessage_Write *pMsg);\n'
     '\tvoid SplitReadSaved(ILTMessage_Read *pMsg);\n'
     '\tbool SplitApplySaved(CPlayerObj& player1);\n', 1),
    (S + 'PlayerObj.cpp',
     '\tSAVE_DWORD( g_pGameServerShell->GetUniqueObjectID() );\n}\n',
     '\tSAVE_DWORD( g_pGameServerShell->GetUniqueObjectID() );\n\n'
     '\tSplitWriteSaved( pMsg );\t// last: Load accepts saves without it\n}\n', 1),
    (S + 'PlayerObj.cpp',
     '\tg_pGameServerShell->SetUniqueObjectID( nUniqueObjectID );\n}\n',
     '\tg_pGameServerShell->SetUniqueObjectID( nUniqueObjectID );\n\n'
     '\tSplitReadSaved( pMsg );\n}\n', 1),
    # A save loaded from the menu brings back the handle of a player's hand-held (third-person) gun
    # model but not its attachment, and changing weapons only re-skins an attached one: player 2 saw
    # player 1 with no gun until the next level (owner, 2026-11-27). Rebuilt the stock way when missing.
    (S + 'Arsenal.h',
     '\t\tvoid\t\t\tHideWeapons( bool bHide );\n',
     '\t\tvoid\t\t\tHideWeapons( bool bHide );\n'
     '\t\tbool\t\t\tSplitEnsureHandModel();\t// splitscreen: re-attach the gun model a loaded save lost\n', 1),
    (S + 'Arsenal.cpp',
     'bool CArsenal::ActivateWeapon( CActiveWeapon *pActiveWeapon )\n{\n',
     'bool CArsenal::SplitEnsureHandModel()\n{\n'
     '\tbool bDid = false;\n'
     '\tfor( ActiveWeaponPtrArray::iterator iter = m_vecpActiveWeapons.begin(); iter != m_vecpActiveWeapons.end(); ++iter )\n'
     '\t{\n'
     '\t\tCActiveWeapon *pActiveWeapon = *iter;\n'
     '\t\tif( !pActiveWeapon || !pActiveWeapon->m_hWeapon )\n'
     '\t\t\tcontinue;\n'
     '\t\tHATTACHMENT hAttachment = NULL;\n'
     '\t\tif( !pActiveWeapon->m_hHHWeaponModel ||\n'
     '\t\t\tg_pLTServer->FindAttachment( m_hObject, pActiveWeapon->m_hHHWeaponModel, &hAttachment ) != LT_OK || !hAttachment )\n'
     '\t\t{\n'
     '\t\t\tif( !ActivateWeapon( pActiveWeapon ))\t// removes what is left of the old one, creates and attaches\n'
     '\t\t\t\tcontinue;\n'
     '\t\t\tbDid = true;\n'
     '\t\t}\n'
     '\t\t// A player carries a left-hand model from the start (ActivateWeapon makes it for the default weapon)\n'
     '\t\t// for dual weapons to show; rebuilt with another gun in hand it is missing: one dual pistol showed.\n'
     '\t\thAttachment = NULL;\n'
     '\t\tif( !m_pPlayer || (pActiveWeapon->m_hDualWeaponModel &&\n'
     '\t\t\tg_pLTServer->FindAttachment( m_hObject, pActiveWeapon->m_hDualWeaponModel, &hAttachment ) == LT_OK && hAttachment ))\n'
     '\t\t\tcontinue;\n'
     '\t\tconst uint32 nIndex = g_pWeaponDB->GetRecordIndex( pActiveWeapon->m_hWeapon );\n'
     '\t\tif( !IsValidWeaponIndex( nIndex ) || !m_pWeapons[nIndex] )\n'
     '\t\t\tcontinue;\n'
     '\t\tif( pActiveWeapon->m_hDualWeaponModel )\n'
     '\t\t{\n'
     '\t\t\tg_pLTServer->RemoveObject( pActiveWeapon->m_hDualWeaponModel );\n'
     '\t\t\tpActiveWeapon->m_hDualWeaponModel = NULL;\n'
     '\t\t}\n'
     '\t\tif( pActiveWeapon->m_sDualWeaponSocket.empty( ))\n'
     '\t\t\tpActiveWeapon->m_sDualWeaponSocket = "LeftHand";\n'
     '\t\tObjectCreateStruct theStruct;\n'
     '\t\ttheStruct.m_ObjectType = OT_MODEL;\n'
     '\t\ttheStruct.m_Flags = FLAG_VISIBLE | FLAG_GOTHRUWORLD;\n'
     '\t\ttheStruct.m_eGroup = ePhysicsGroup_NonSolid;\n'
     '\t\ttheStruct.m_NextUpdate = 1.0f;\n'
     '\t\tCommonWeaponSetup( m_hObject, pActiveWeapon->m_sDualWeaponSocket.c_str(), theStruct );\n'
     '\t\tCHHWeaponModel *pDual = dynamic_cast<CHHWeaponModel*>(g_pLTServer->CreateObject( g_pLTServer->GetClass( "CHHWeaponModel" ), &theStruct ));\n'
     '\t\tif( !pDual || !pDual->m_hObject )\n'
     '\t\t\tcontinue;\n'
     '\t\tpDual->SetupDualWeaponModel( m_pWeapons[nIndex], pActiveWeapon->m_hWeapon, WDB_WEAPON_LeftHandWeapon );\n'
     '\t\tpActiveWeapon->m_hDualWeaponModel = pDual->m_hObject;\n'
     '\t\tLTVector vZero( 0, 0, 0 );\n'
     '\t\tLTRotation rZero;\n'
     '\t\tg_pLTServer->CreateAttachment( m_hObject, pActiveWeapon->m_hDualWeaponModel, pActiveWeapon->m_sDualWeaponSocket.c_str(), &vZero, &rZero, &hAttachment );\n'
     '\t\tg_pCommonLT->SetObjectFlags( pActiveWeapon->m_hDualWeaponModel, OFT_User, USRFLG_ATTACH_HIDE1SHOW3, USRFLG_ATTACH_HIDE1SHOW3 );\n'
     '\t\t// Shown only while the gun in hand is a dual one, as ChangeWeapon does.\n'
     '\t\tconst bool bDual = !!g_pWeaponDB->GetRecordLink( g_pWeaponDB->GetWeaponData( pActiveWeapon->m_hWeapon, IsAI( m_hObject )), WDB_WEAPON_rSingleWeapon );\n'
     '\t\tg_pCommonLT->SetObjectFlags( pActiveWeapon->m_hDualWeaponModel, OFT_Flags, bDual ? FLAG_VISIBLE : 0, FLAG_VISIBLE );\n'
     '\t\tbDid = true;\n'
     '\t}\n'
     '\treturn bDid;\n'
     '}\n\n'
     'bool CArsenal::ActivateWeapon( CActiveWeapon *pActiveWeapon )\n{\n', 1),
]

files = {}
for rel, old, new, count in EDITS:
    if rel not in files:
        with open(os.path.join(sys.argv[1], rel), 'rb') as f:
            raw = f.read().decode('latin-1')
        if 'SplitSaved' in raw:
            print('already patched', rel)
            raise SystemExit(0)
        files[rel] = [raw.replace('\r\n', '\n'), '\r\n' in raw]
    text = files[rel][0]
    if text.count(old) != count:
        raise SystemExit('%s: %d matches, want %d, for %r' % (rel, text.count(old), count, old[:80]))
    files[rel][0] = text.replace(old, new)
for rel, (text, crlf) in files.items():
    if crlf:
        text = text.replace('\n', '\r\n')
    with open(os.path.join(sys.argv[1], rel), 'wb') as f:
        f.write(text.encode('latin-1'))
print('save patched')
