"""Player 2's flashlight. Usage: python -I patch_flashlight.py <source tree>

Player 2 has their own instance of the stock first-person flashlight (SplitFlash.inl) and battery,
and the server keeps the AI's beam stimulus for them (SplitFlashServer.inl).
1. That instance must not tell the server "player 1's flashlight is on" (the record's
   SendOnOffStateToServer): player 2 sends their own message.
2. Player 2's HUD copy of the stock flashlight bar reads player 2's battery (CPlayerMgr's getters
   answer from g_pSplitStats, like the slow-mo ones in patch_slowmo.py).
"""
import os
import sys

S = 'Game/ObjectDLL/'
C = 'Game/ClientShellDLL/'
EDITS = [
    (S + 'PlayerObj.h',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n'
     '\tvoid SplitSetFlashlight(bool bOn);\t// player 2\'s flashlight (SplitFlashServer.inl)\n'
     '\tvoid UpdateSplitFlashlight();\n', 1),
    (C + 'FlashLight.cpp',
     '#include "FlashLight.h"\n',
     '#include "FlashLight.h"\n'
     'extern Flashlight* g_pSplitQuietFlashlight;\t// player 2\'s: reports through MID_SPLITSCREEN instead\n', 1),
    (C + 'FlashLight.cpp',
     '\tif( m_bSendOnOffStateToServer && !IsMultiplayerGameClient())\n',
     '\tif( m_bSendOnOffStateToServer && !IsMultiplayerGameClient() && this != g_pSplitQuietFlashlight )\n', 1),
    (C + 'FlashLight.cpp',
     '\tif( m_bSendOnOffStateToServer && !IsMultiplayerGameClient() )\n',
     '\tif( m_bSendOnOffStateToServer && !IsMultiplayerGameClient() && this != g_pSplitQuietFlashlight )\n', 1),
    (C + 'PlayerMgr.h',
     '\tFlashlight* GetFlashLight() const { return m_pFlashLight; }',
     '\tFlashlight* GetFlashLight() const { return g_pSplitStats ? g_pSplitStats->pFlashlight : m_pFlashLight; }', 1),
    (C + 'PlayerMgr.h',
     '\tdouble\tGetFlashlightCharge( ) const { return m_fFlashlightCharge; }',
     '\tdouble\tGetFlashlightCharge( ) const { return g_pSplitStats ? g_pSplitStats->fFlashCharge : m_fFlashlightCharge; }', 1),
    (C + 'PlayerMgr.h',
     '\tfloat\tGetFlashlightMaxCharge( ) const { return m_fFlashlightMaxCharge; }',
     '\tfloat\tGetFlashlightMaxCharge( ) const { return g_pSplitStats ? g_pSplitStats->fFlashMax : m_fFlashlightMaxCharge; }', 1),
]

files = {}
for rel, old, new, count in EDITS:
    if rel not in files:
        with open(os.path.join(sys.argv[1], rel), 'rb') as f:
            raw = f.read().decode('latin-1')
        if 'SplitSetFlashlight' in raw or 'g_pSplitQuietFlashlight' in raw or '->fFlashCharge' in raw:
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
print('flashlight patched')
