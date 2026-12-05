"""Wire splitscreen into the SDK source. Each edit must match exactly once.

Usage: python -I patch_split.py <source tree>
"""
import os
import sys

C = 'Game/ClientShellDLL/'
EDITS = [
    (C + 'PlayerCamera.cpp',
     '#include "iltinput.h"',
     '#include "iltinput.h"\n#include "SplitView.h"'),
    (C + 'PlayerCamera.cpp',
     '\tg_pLTClient->GetRenderer()->RenderCamera( m_hCamera );',
     '\tSplitView::Render( m_hCamera );'),
    # Test runs only (the runner sets FEAR_SPLIT_LOG): keep drawing without focus, so a run
    # doesn't need the owner's foreground, and skip "press any key", so it needs no fake input.
    (C + 'GameClientShell.cpp',
     '\tif (!m_bMainWindowFocus) return;',
     '\tif (!m_bMainWindowFocus && !::SplitTestEnv("FEAR_SPLIT_LOG", NULL, 0)) return;'),
    (C + 'ScreenPostload.cpp',
     '\tif( !m_bPressAnyKey && !m_nLoadDelay )',
     '\tif( m_bPressAnyKey && ::SplitTestEnv("FEAR_SPLIT_LOG", NULL, 0) &&\n'
     '\t\t!GetConsoleInt("SplitTestPostload", 0) ) m_bPressAnyKey = false;\n'
     '\tif( !m_bPressAnyKey && !m_nLoadDelay )'),
]

for rel, old, new in EDITS:
    path = os.path.join(sys.argv[1], rel)
    with open(path, 'rb') as f:
        data = f.read()
    nl = b'\r\n' if b'\r\n' in data else b'\n'
    o, n = [s.encode('latin-1').replace(b'\n', nl) for s in (old, new)]
    if data.count(n) == 1:
        print('already', rel)
        continue
    if data.count(o) != 1:
        raise SystemExit('%s: %d matches for %r' % (rel, data.count(o), old[:60]))
    with open(path, 'wb') as f:
        f.write(data.replace(o, n))
    print('patched', rel)
