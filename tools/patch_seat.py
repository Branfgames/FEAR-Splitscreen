"""Wire player 2 (a CPlayerObj without an engine client) into the game code.

Usage: python -I patch_seat.py <source tree>
"""
import glob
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


EDITS = [
    # ---- server: the seat itself
    (S + 'PlayerObj.h',
     '\tvoid SetClient(HCLIENT hClient);',
     '\tvoid SetClient(HCLIENT hClient);\n'
     '\n'
     '\t// Splitscreen: see SplitSeatServer.inl.\n'
     '\tvoid HandleSplitMessage(ILTMessage_Read *pMsg);\n'
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n'
     'private:\n'
     '\tstatic CPlayerObj* FindSplitSeat();\n'
     '\tstatic bool CreateSplitSeat(CPlayerObj& player1);\n'
     '\tbool UpdateSplitSeat();\n'
     '\tvoid HandleSplitMove(ILTMessage_Read *pMsg);\n'
     '\tvoid PlaceSplitSeat(CPlayerObj& player1);\n'
     '\tuint8 m_nSplitSeat;\n'
     '\tuint8 m_nSplitMoveCode;\n'
     'public:'),
    (S + 'PlayerObj.cpp',
     '\tm_lstPlayerObjs.push_back( this );',
     '\tm_nSplitSeat = 0;\n\tm_nSplitMoveCode = 0;\n\tm_lstPlayerObjs.push_back( this );'),
    (S + 'PlayerObj.cpp',
     '\tm_nClientId = (uint8)g_pLTServer->GetClientID( pGameClientData->GetClient( ));\n',
     '\tif( pGameClientData )\n'
     '\t\tm_nClientId = (uint8)g_pLTServer->GetClientID( pGameClientData->GetClient( ));\n'
     '\telse\n'
     '\t\tm_nSplitSeat = 1;\n'),
    (S + 'PlayerObj.cpp',
     'pStruct->SetName(DEFAULT_PLAYERNAME);',
     'pStruct->SetName(m_nSplitSeat ? "Player2" : DEFAULT_PLAYERNAME);'),
    (S + 'PlayerObj.cpp',
     '\tif( !GetClient( ))\n\t{\n\t\treturn false;\n\t}',
     '\tif( !GetClient( ))\n\t{\n\t\treturn m_nSplitSeat ? UpdateSplitSeat( ) : false;\n\t}'),
    (S + 'PlayerObj.cpp',
     '\tMoveObjectToFloor(m_hObject);',
     '\tMoveObjectToFloor(m_hObject);\n\t++m_nSplitMoveCode;'),
    (S + 'PlayerObj.cpp',
     '\tuint8 nTeamId = CTeamMgr::Instance( ).GetTeamIdOfPlayer(',
     '\tif( !GetClient( ))\n\t\treturn INVALID_TEAM;\n'
     '\tuint8 nTeamId = CTeamMgr::Instance( ).GetTeamIdOfPlayer('),
    (S + 'GameServerShell.cpp',
     '\t\tcase MID_PLAYER_UPDATE:\t\t\t\tHandlePlayerUpdate',
     '\t\tcase MID_SPLITSCREEN:\n'
     '\t\t\tif( CPlayerObj* pSplitOwner = GetPlayerFromHClient( hSender ))\n'
     '\t\t\t\tpSplitOwner->HandleSplitMessage( pMsg );\n'
     '\t\t\tbreak;\n'
     '\t\tcase MID_PLAYER_UPDATE:\t\t\t\tHandlePlayerUpdate'),
    # "The player" in story and AI code stays player 1: one owner of the story.
    (S + 'CharacterMgr.cpp',
     'CPlayerObj* CCharacterMgr::FindPlayer()\n{\n'
     '\tCCharacter** pChar = m_playerList.GetItem(TLIT_FIRST);\n',
     'CPlayerObj* CCharacterMgr::FindPlayer()\n{\n'
     '\tCCharacter** pChar = m_playerList.GetItem(TLIT_FIRST);\n'
     '\twhile( pChar && *pChar && ((CPlayerObj*)*pChar)->IsSplitSeat( ))\n'
     '\t\tpChar = m_playerList.GetItem(TLIT_NEXT);\n'),

    # ---- client
    (C + 'GameClientShell.cpp',
     '\t// Let interface handle message first...\n',
     '\tif( messageID == MID_SPLITSCREEN )\n'
     '\t{\n'
     '\t\tSplitSeats::OnMessage( cSubMsg );\n'
     '\t\treturn;\n'
     '\t}\n\n'
     '\t// Let interface handle message first...\n'),
    (C + 'GameClientShell.cpp',
     '\tg_pPlayerMgr->UpdatePlaying();',
     '\tg_pPlayerMgr->UpdatePlaying();\n\tSplitSeats::Update();'),
    (C + 'GameClientShell.cpp',
     'void CGameClientShell::OnExitWorld()\n{',
     'void CGameClientShell::OnExitWorld()\n{\n\tSplitSeats::OnExitWorld();'),
    (C + 'CMoveMgr.cpp',
     '((ILTClientPhysics*)g_pPhysicsLT)->MovePushObjects(hObj, *pPos, &m_hObject.GetData(), 1);',
     '{\n'
     '\t\t\tHOBJECT aPush[4] = { m_hObject };\n'
     '\t\t\tconst uint32 nPush = SplitSeats::AddPushObjects(aPush, 1);\n'
     '\t\t\t((ILTClientPhysics*)g_pPhysicsLT)->MovePushObjects(hObj, *pPos, aPush, nPush);\n'
     '\t\t}'),
    (C + 'CMoveMgr.cpp',
     '((ILTClientPhysics*)g_pPhysicsLT)->RotatePushObjects(hObj, *pNewRot, &m_hObject.GetData(), 1);',
     '{\n'
     '\t\t\tHOBJECT aPush[4] = { m_hObject };\n'
     '\t\t\tconst uint32 nPush = SplitSeats::AddPushObjects(aPush, 1);\n'
     '\t\t\t((ILTClientPhysics*)g_pPhysicsLT)->RotatePushObjects(hObj, *pNewRot, aPush, nPush);\n'
     '\t\t}'),
    # Player 1's leg direction from the stick by its angle (8 sectors, as player 2's): the stock code is
    # made for keys and goes diagonal on any sideways amount, and a thumb is never exactly straight
    # (player 2 saw player 1's legs diagonal while running straight ahead). Animation only; the
    # movement still follows the stick exactly.
    (C + 'CMoveMgr.cpp',
     '\t\t// See if the player is trying to go in opposite directions...\n',
     '\t\tif( !bForceForward && (vAxisMovement.x != 0.0f || vAxisMovement.y != 0.0f) && !SplitTestEnv("FEAR_SPLIT_STOCKDIR", NULL, 0) &&\n'
     '\t\t\t!CBindMgr::GetSingleton().IsCommandOn(COMMAND_ID_FORWARD) && !CBindMgr::GetSingleton().IsCommandOn(COMMAND_ID_REVERSE) &&\n'
     '\t\t\t!CBindMgr::GetSingleton().IsCommandOn(COMMAND_ID_STRAFE_LEFT) && !CBindMgr::GetSingleton().IsCommandOn(COMMAND_ID_STRAFE_RIGHT) )\n'
     '\t\t{\n'
     '\t\t\tconst float fStickLen = sqrtf( vAxisMovement.x * vAxisMovement.x + vAxisMovement.y * vAxisMovement.y );\n'
     '\t\t\tconst bool bStickF = vAxisMovement.y > fStickLen * 0.38f, bStickB = vAxisMovement.y < -fStickLen * 0.38f;\n'
     '\t\t\tconst bool bStickR = bAllowStrafe && vAxisMovement.x > fStickLen * 0.38f;\n'
     '\t\t\tconst bool bStickL = bAllowStrafe && vAxisMovement.x < -fStickLen * 0.38f;\n'
     '\t\t\tEnumAnimProp eStickDir = kAP_None;\n'
     '\t\t\tif( bStickF )\t\teStickDir = bStickL ? kAP_MDIR_ForeLeft : (bStickR ? kAP_MDIR_ForeRight : kAP_MDIR_Forward);\n'
     '\t\t\telse if( bStickB )\teStickDir = bStickL ? kAP_MDIR_BackLeft : (bStickR ? kAP_MDIR_BackRight : kAP_MDIR_Backward);\n'
     '\t\t\telse if( bStickL )\teStickDir = kAP_MDIR_Left;\n'
     '\t\t\telse if( bStickR )\teStickDir = kAP_MDIR_Right;\n'
     '\t\t\tif( eStickDir != kAP_None )\n'
     '\t\t\t\tCPlayerBodyMgr::Instance( ).SetAnimProp( kAPG_MovementDir, eStickDir );\n'
     '\t\t}\n\n'
     '\t\t// See if the player is trying to go in opposite directions...\n'),
    # Player 2 sees player 1's world model: send it the non-local ("mp") animations, as multiplayer
    # does. The local ones are made for the first-person camera (legs looked sideways from outside).
    (C + 'PlayerBodyMgr.cpp',
     '\t\t\t\tif( IsMultiplayerGameClient( ) && apContexts[nContext]->PropsChanged( ))',
     '\t\t\t\tif( (IsMultiplayerGameClient( ) && apContexts[nContext]->PropsChanged( )) || SplitSeats::IsActive( ))'),
]

if 'SplitSeatServer.inl' in load(S + 'PlayerObj.cpp')[0]:
    print('already patched')
    raise SystemExit(0)

for rel, old, new in EDITS:
    text, crlf = load(rel)
    if text.count(old) != 1:
        raise SystemExit('%s: %d matches for %r' % (rel, text.count(old), old[:80]))
    save(rel, text.replace(old, new), crlf)


def after_includes(rel, line):
    """Put an include straight after the precompiled-header include."""
    text, crlf = load(rel)
    m = re.search(r'^[ \t]*#include [<"]stdafx.h[>"][^\n]*\n', text, re.I | re.M)
    if not m:
        raise SystemExit('%s: no stdafx include' % rel)
    save(rel, text[:m.end()] + line + '\n' + text[m.end():], crlf)


def append(rel, line):
    text, crlf = load(rel)
    save(rel, text.rstrip('\n') + '\n\n' + line + '\n', crlf)


after_includes(S + 'GameServerShell.cpp', '#include "SplitShared.h"')
after_includes(C + 'GameClientShell.cpp', '#include "SplitShared.h"\n#include "SplitSeatClient.h"')
after_includes(C + 'CMoveMgr.cpp', '#include "SplitSeatClient.h"')
after_includes(C + 'PlayerCamera.cpp', '#include "SplitSeatClient.h"')
after_includes(C + 'PlayerBodyMgr.cpp', '#include "SplitSeatClient.h"')
after_includes(S + 'PlayerObj.cpp', '#include "SplitShared.h"')
after_includes(S + 'CharacterMgr.cpp', '#include "PlayerObj.h"')

# The broadcast hazard: every send addressed to one player's client goes through the guard.
TO_PLAYER = re.compile(
    r'g_pLTServer->SendToClient(\s*\([^;\n]*,\s*(?:[\w]+(?:->|\.))?GetClient\(\s*\)\s*,)')
BY_VARIABLE = re.compile(r'g_pLTServer->SendToClient(\s*\([^;\n]*,\s*hClient\s*,)')
VARIABLE_FILES = {'arsenal.cpp', 'playerinventory.cpp', 'pickupitem.cpp', 'gearitems.cpp', 'camera.cpp'}
guarded = 0
for path in sorted(glob.glob(os.path.join(root, S, '*.cpp'))):
    rel = S + os.path.basename(path)
    text, crlf = load(rel)
    new, n = TO_PLAYER.subn(r'SplitSendToPlayer\1', text)
    if os.path.basename(path).lower() in VARIABLE_FILES:
        new, k = BY_VARIABLE.subn(r'SplitSendToPlayer\1', new)
        n += k
    if n:
        save(rel, new, crlf)
        if '#include "SplitShared.h"' not in new:
            after_includes(rel, '#include "SplitShared.h"')
        guarded += n

append(S + 'PlayerObj.cpp', '#include "SplitSeatServer.inl"')
append(C + 'GameClientShell.cpp', '#include "SplitSeatClient.inl"')
print('seat patched, guarded sends=%d' % guarded)
