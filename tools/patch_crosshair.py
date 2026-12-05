"""A crosshair in the middle of each player's view. Usage: python -I patch_crosshair.py <source tree>"""
import os
import sys

C = 'Game/ClientShellDLL/'
EDITS = [
    (C + 'HUDCrosshair.h',
     '\tvoid    RenderCrosshair(const LTVector2& vPos, bool bInterface = false);',
     '\tvoid    RenderCrosshair(const LTVector2& vPos, bool bInterface = false, float fSplitSpread = -1.0f);'),
    (C + 'HUDCrosshair.cpp',
     '#include "HUDCrosshair.h"',
     '#include "HUDCrosshair.h"\n#include "SplitCrosshair.h"'),
    (C + 'HUDCrosshair.cpp',
     'void CHUDCrosshair::RenderCrosshair(const LTVector2& vPos, bool bInterface /* = false */)',
     'void CHUDCrosshair::RenderCrosshair(const LTVector2& vPos, bool bInterface /* = false */, float fSplitSpread)'),
    (C + 'HUDCrosshair.cpp',
     '\tif (fInside > m_fMaxSize)',
     '\tif (fSplitSpread >= 0.0f)\n'
     '\t\tfInside = floorf( g_vtPerturbScale.GetFloat() * fSplitSpread );\n'
     '\tif (fInside > m_fMaxSize)'),
    (C + 'HUDCrosshair.cpp',
     '\tif( !CanShowCrosshair( ))\n',
     '\t// Player 2\'s, before the checks on player 1\'s camera and zoom. Then player 1\'s in their view.\n'
     '\tm_vCenter.x = (float)(g_pInterfaceResMgr->GetScreenWidth()-1) / 2.0f;\n'
     '\tm_vCenter.y = (float)(g_pInterfaceResMgr->GetScreenHeight()-1) / 2.0f;\n'
     '\tSplitCrosshair split;\n'
     '\tif (SplitGetCrosshair(split))\n'
     '\t{\n'
     '\t\tm_vCenter = split.vPlayer1;\n'
     '\t\tSplitDrawStatus();\n'
     '\t\tif (m_bEnabled && !g_vtDisableCrosshair.GetFloat() && split.bShowPlayer2)\n'
     '\t\t{\n'
     '\t\t\tSetRenderState();\n'
     '\t\t\tRenderCrosshair(split.vPlayer2, false, split.fSpread2);\n'
     '\t\t}\n'
     '\t}\n'
     '\tif( !CanShowCrosshair( ))\n'),
]

files = {}
for rel, old, new in EDITS:
    if rel not in files:
        with open(os.path.join(sys.argv[1], rel), 'rb') as f:
            raw = f.read().decode('latin-1')
        files[rel] = [raw.replace('\r\n', '\n'), '\r\n' in raw]
        if 'fSplitSpread' in raw:
            print('already', rel)
            raise SystemExit(0)
    text = files[rel][0]
    if text.count(old) != 1:
        raise SystemExit('%s: %d matches for %r' % (rel, text.count(old), old[:70]))
    files[rel][0] = text.replace(old, new)
for rel, (text, crlf) in files.items():
    if crlf:
        text = text.replace('\n', '\r\n')
    with open(os.path.join(sys.argv[1], rel), 'wb') as f:
        f.write(text.encode('latin-1'))
print('crosshair patched')
