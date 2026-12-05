"""Hook the test-only diagnostics into the client. Usage: python -I patch_diag.py <source tree>"""
import os
import sys

path = os.path.join(sys.argv[1], 'Game', 'ClientShellDLL', 'GameClientShell.cpp')
with open(path, 'rb') as f:
    data = f.read()
if b'SplitDiag' in data:
    raise SystemExit(0)
nl = b'\r\n' if b'\r\n' in data else b'\n'
anchor = (b'\tCClientShellScopeTracker cScopeTracker;' + nl + nl +
          b'\t// check to see if we need to change the default user directory')
inc = b'#include "GameClientShell.h"'
if data.count(anchor) != 1 or data.count(inc) != 1:
    raise SystemExit('anchors not found')
data = data.replace(anchor, anchor.replace(
    nl, nl + b'\tSplitDiag::Install(g_pLTClient);' + nl, 1))
# The header must come after the last include, so put it before the first function banner that follows.
at = data.index(b'// ---', data.rindex(b'#include'))
data = data[:at] + b'#include "SplitDiag.h"' + nl + nl + data[at:]
with open(path, 'wb') as f:
    f.write(data)
print('diag hooked')
