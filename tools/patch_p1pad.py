"""Feed player 1's controller into CBindMgr. Usage: python -I patch_p1pad.py <source tree>"""
import os
import re
import sys

path = os.path.join(sys.argv[1], 'Game', 'ClientShellDLL', 'BindMgr.cpp')
with open(path, 'rb') as f:
    data = f.read()
crlf = b'\r\n' in data
s = data.decode('latin-1').replace('\r\n', '\n')
if 'SplitP1' in s:
    print('already')
    raise SystemExit(0)

EDITS = [
    ('\treturn fResult;\n}\n',
     None),  # handled below: only inside GetExtremalCommandValue
    ('\tm_aLastCommandStates.swap(m_aCommandStates);\n',
     '\tSplitP1::Poll();\n'
     '\tif (m_aCommandStates.size() < SplitP1::NumCommands())\n'
     '\t{\n'
     '\t\tm_aCommandStates.resize(SplitP1::NumCommands(), false);\n'
     '\t\tm_aLastCommandStates.resize(SplitP1::NumCommands(), false);\n'
     '\t\tm_aClearCommandStates.resize(SplitP1::NumCommands(), false);\n'
     '\t}\n\n'
     '\tm_aLastCommandStates.swap(m_aCommandStates);\n'),
    ('\t// Clear any commands which are marked to be cleared.  This must be done\n',
     '\tfor (uint32 nPadCommand = 0; nPadCommand < SplitP1::NumCommands(); ++nPadCommand)\n'
     '\t{\n'
     '\t\tif (SplitP1::IsOn(nPadCommand))\n'
     '\t\t\tm_aCommandStates[nPadCommand] = true;\n'
     '\t}\n\n'
     '\t// Clear any commands which are marked to be cleared.  This must be done\n'),
]
for old, new in EDITS[1:]:
    if s.count(old) != 1:
        raise SystemExit('%d matches for %r' % (s.count(old), old[:60]))
    s = s.replace(old, new)

start = s.index('float CBindMgr::GetExtremalCommandValue(')
end = s.index('\treturn fResult;', start)
s = (s[:end] +
     '\tif (m_bInputEnabled)\n'
     '\t{\n'
     '\t\tconst float fPad = SplitP1::Value(nCommand);\n'
     '\t\tif (fabsf(fPad) > fabsf(fResult))\n'
     '\t\t\tfResult = fPad;\n'
     '\t}\n' + s[end:])

m = re.search(r'^[ \t]*#include [<"]stdafx.h[>"][^\n]*\n', s, re.I | re.M)
if not m:
    raise SystemExit('no stdafx include')
s = s[:m.end()] + '#include "SplitP1.h"\n' + s[m.end():]
s = s.rstrip('\n') + '\n\n#include "SplitP1.inl"\n'
if crlf:
    s = s.replace('\n', '\r\n')
with open(path, 'wb') as f:
    f.write(s.encode('latin-1'))
print('player 1 pad patched')
