"""Wire the platform fixes (DPI, DirectInput device list, window) and pad menus into the client.

Usage: python -I patch_platform.py <source tree>    (after patch_diag.py)
"""
import os
import sys

SHELL = 'Game/ClientShellDLL/GameClientShell.cpp'
EDITS = [
    ('#include "SplitDiag.h"',
     '#include "SplitDiag.h"\n#include "SplitPlatform.h"\n#include "SplitWindow.h"\n#include "SplitMenu.inl"'),
    ('\t// Initialize the renderer\n',
     '\tSplitWindow::StartMode(rMode);\n\n\t// Initialize the renderer\n'),
    # Menus first: CBindMgr must already know which presses a menu used.
    ('\t// Update the input (Happens first to simulate the old way OnCommandOn/Off got called.)\n',
     '\tSplitWindow::Update();\n'
     '\tSplitMenu::Update();\n\n'
     '\t// Update the input (Happens first to simulate the old way OnCommandOn/Off got called.)\n'),
    ('\tg_pInterfaceMgr->OnMouseWheel(ptCursor.x,ptCursor.y,zDelta);',
     '\tint nWheelX = ptCursor.x, nWheelY = ptCursor.y;\n'
     '\tSplitWindow::ToGame(nWheelX, nWheelY);\n'
     '\tg_pInterfaceMgr->OnMouseWheel(nWheelX,nWheelY,zDelta);'),
]
for handler in ('OnLButtonUp', 'OnLButtonDown', 'OnLButtonDblClick', 'OnRButtonUp', 'OnRButtonDown',
                'OnRButtonDblClick', 'OnMouseMove'):
    call = '\tg_pInterfaceMgr->%s(x,y);' % handler
    EDITS.append((call, '\tSplitWindow::ToGame(x, y);\n' + call))

path = os.path.join(sys.argv[1], SHELL)
with open(path, 'rb') as f:
    data = f.read()
if b'SplitPlatform' in data:
    print('already')
    raise SystemExit(0)
nl = b'\r\n' if b'\r\n' in data else b'\n'
for old, new in EDITS:
    o, n = [s.encode('latin-1').replace(b'\n', nl) for s in (old, new)]
    if data.count(o) != 1:
        raise SystemExit('%d matches for %r' % (data.count(o), old[:60]))
    data = data.replace(o, n)
with open(path, 'wb') as f:
    f.write(data)
print('platform patched')
