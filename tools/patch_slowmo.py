"""Slow-mo for both players. Usage: python -I patch_slowmo.py <source tree>

Owner's choice: each player has their own meter and either one starts slow-mo for everyone. Only the
one who started it spends their meter (SplitSlowMoServer.inl keeps who that is). Stock single player
spends every player's meter, as there was only ever one player.

Server: only the owner's meter drains; player 1 can't start while down or end player 2's slow-mo.
Client: a slow-mo player 2 started is, for player 1's client, like a scripted one (no drain, RB
doesn't end it). Player 2's HUD has its own copy of the stock slow-mo bar (CPlayerMgr's meter
getters answer from g_pSplitStats, like CPlayerStats' in patch_hud.py).
"""
import os
import sys

S = 'Game/ObjectDLL/'
C = 'Game/ClientShellDLL/'
EDITS = [
    # Server.
    (S + 'PlayerObj.h',
     '\nclass CPlayerObj : public CCharacter\n',
     '\nextern LTObjRef g_hSplitSlowMoOwner;\t// who started the slow-mo in progress (SplitSlowMoServer.inl)\n'
     '\nclass CPlayerObj : public CCharacter\n', 1),
    (S + 'PlayerObj.h',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n'
     '\tbool SplitSlowMoMayStart();\t// slow-mo for both players (SplitSlowMoServer.inl)\n'
     '\tbool SplitSlowMoMayEnd() const;\n'
     '\tvoid HandleSplitSlowMo(CPlayerObj& player1);\n'
     '\tvoid SplitEndOwnSlowMo();\n'
     '\tvoid SplitCopySlowMo(CPlayerObj& player1);\n'
     '\tvoid WriteSplitSlowMo(ILTMessage_Write *pMsg);\n'
     '\tvoid SplitLogSlowMo(CPlayerObj& player1);\n', 1),
    (S + 'PlayerInventory.h',
     '\tvoid\t\t\tSetSlowMoCharge( float fCharge ) { m_fSlowMoCharge = fCharge; }\n',
     '\tvoid\t\t\tSetSlowMoCharge( float fCharge ) { m_fSlowMoCharge = fCharge; }\n'
     '\tvoid\t\t\tSplitSetSlowMoMax( float fMax ) { m_fSlowMoMaxCharge = fMax; }\n', 1),
    # Only the player who started it spends their meter.
    (S + 'PlayerObj.cpp',
     '\tbool bUpdateCharge = !(dwFlags & kDontUpdateCharge);\n',
     '\tbool bUpdateCharge = !(dwFlags & kDontUpdateCharge);\n'
     '\tif( !IsMultiplayerGameServer( ) && bPlayerControlled && g_hSplitSlowMoOwner && g_hSplitSlowMoOwner != m_hObject )\n'
     '\t\tbUpdateCharge = false;\n', 1),
    (S + 'PlayerObj.cpp',
     '\tif (eType == kSlowMoStart)\n\t{\n',
     '\tif (eType == kSlowMoStart)\n\t{\n'
     '\t\tif (!SplitSlowMoMayStart())\n\t\t\treturn;\n', 1),
    (S + 'PlayerObj.cpp',
     '\telse if (eType == kSlowMoEnd)\n\t{\n',
     '\telse if (eType == kSlowMoEnd)\n\t{\n'
     '\t\tif (!SplitSlowMoMayEnd())\n\t\t\treturn;\n', 1),
    (S + 'GameServerShell.cpp',
     '\tcMsg.Writeuint32( g_pLTServer->GetClientID( hActivator ));\n',
     '\tconst bool bSplitSeat = !IsMultiplayerGameServer( ) && ( nSlowMoFlags & CPlayerObj::kPlayerControlled ) &&\n'
     '\t\tg_hSplitSlowMoOwner && IsPlayer( g_hSplitSlowMoOwner ) &&\n'
     '\t\t(( CPlayerObj* )g_pLTServer->HandleToObject( g_hSplitSlowMoOwner ))->IsSplitSeat( );\n'
     '\tcMsg.Writeuint32( bSplitSeat ? SPLIT_SLOWMO_SEAT : g_pLTServer->GetClientID( hActivator ));\n', 1),
    (S + 'GameServerShell.cpp',
     '\tm_hSlowMoRecord = NULL;\n\n\t// End the slowmo effect.\n',
     '\tm_hSlowMoRecord = NULL;\n\tg_hSplitSlowMoOwner = NULL;\n\n\t// End the slowmo effect.\n', 1),

    # Client: player 1's meter while player 2's slow-mo runs.
    (C + 'PlayerMgr.cpp',
     'void CPlayerMgr::HandleMsgSlowMo( ILTMessage_Read *pMsg )\n{\n',
     '#include "SplitShared.h"\nextern bool g_bSplitSlowMoSeat;\t// player 2 started the slow-mo (SplitSeatClient.inl)\n\n'
     'void CPlayerMgr::HandleMsgSlowMo( ILTMessage_Read *pMsg )\n{\n', 1),
    (C + 'PlayerMgr.cpp',
     '\t\t\tuint32 nActivatorID = pMsg->Readuint32( );\n',
     '\t\t\tuint32 nActivatorID = pMsg->Readuint32( );\n'
     '\t\t\tif( !IsMultiplayerGameClient( ))\n\t\t\t{\n'
     '\t\t\t\tg_bSplitSlowMoSeat = ( nActivatorID == SPLIT_SLOWMO_SEAT );\n'
     '\t\t\t\tif( g_bSplitSlowMoSeat )\n\t\t\t\t\tbPlayer = false;\t// player 2\'s meter, not ours\n\t\t\t}\n', 1),
    (C + 'PlayerMgr.cpp',
     '\t\t\tbool bDoTransition = pMsg->Readbool( );\n\t\t\tm_fSlowMoCurCharge = pMsg->Readfloat();\n',
     '\t\t\tbool bDoTransition = pMsg->Readbool( );\n'
     '\t\t\tconst float fSplitCharge = pMsg->Readfloat();\n'
     '\t\t\tif( !g_bSplitSlowMoSeat )\n\t\t\t\tm_fSlowMoCurCharge = fSplitCharge;\t// else player 2\'s\n'
     '\t\t\tg_bSplitSlowMoSeat = false;\n', 1),
    # Player 2's slow-mo bar.
    (C + 'PlayerMgr.h',
     '\nclass CPlayerMgr ',
     '\n#include "SplitStats.h"\n\nclass CPlayerMgr ', 1),
    (C + 'PlayerMgr.h',
     '\tdouble\tGetSlowMoCurCharge( ) const { return m_fSlowMoCurCharge; }',
     '\tdouble\tGetSlowMoCurCharge( ) const { return g_pSplitStats ? g_pSplitStats->fSlowMoCur : m_fSlowMoCurCharge; }', 1),
    (C + 'PlayerMgr.h',
     '\tfloat\tGetSlowMoMinCharge( ) const { return m_fSlowMoMinCharge; }',
     '\tfloat\tGetSlowMoMinCharge( ) const { return g_pSplitStats ? g_pSplitStats->fSlowMoMin : m_fSlowMoMinCharge; }', 1),
    (C + 'PlayerMgr.h',
     '\tfloat\tGetSlowMoMaxCharge( ) const { return m_fSlowMoMaxCharge; }',
     '\tfloat\tGetSlowMoMaxCharge( ) const { return g_pSplitStats ? g_pSplitStats->fSlowMoMax : m_fSlowMoMaxCharge; }', 1),
    (C + 'PlayerMgr.h',
     '\tfloat\tGetSlowMoRecharge( ) const { return m_fSlowMoRecharge; }',
     '\tfloat\tGetSlowMoRecharge( ) const { return g_pSplitStats ? g_pSplitStats->fSlowMoRecharge : m_fSlowMoRecharge; }', 1),
    # Boosters are shared: player 1's bar announces the new maximum, player 2's copy doesn't.
    (C + 'HUDSlowMo.cpp',
     '\t\t\tg_pGameMsgs->AddMessage("HUD_SlowMoMax",kMsgDefault);',
     '\t\t\tif (!g_pSplitStats)\n\t\t\t\tg_pGameMsgs->AddMessage("HUD_SlowMoMax",kMsgDefault);', 1),
]

files = {}
for rel, old, new, count in EDITS:
    if rel not in files:
        with open(os.path.join(sys.argv[1], rel), 'rb') as f:
            raw = f.read().decode('latin-1')
        if 'SplitSlowMo' in raw or 'SplitSetSlowMoMax' in raw or '->fSlowMo' in raw:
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
print('slowmo patched')
