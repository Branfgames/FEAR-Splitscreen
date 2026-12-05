"""First run with two pads and no keyboard. Usage: python -I patch_firstrun.py <source tree>

- Stock auto-detect sets a 4:3 resolution on the first run, which would be stretched over the
  borderless window. Keep the quality detection and skip only the resolution then.
- "Create profile" prefills the current name, which is always taken, so without a keyboard A loops
  on "already exists". Prefill the first free name instead ("Player 2").
"""
import os
import sys

C = 'Game/ClientShellDLL/'
EDITS = [
    (C + 'ScreenMain.cpp',
     '\tCPerformanceMgr::Instance().ApplyQueuedConsoleChanges(true);\n',
     '\tconst bool bBorderless = GetConsoleInt("Windowed", 0) && GetConsoleInt("SplitBorderless", 1);\n'
     '\tCPerformanceMgr::Instance().ApplyQueuedConsoleChanges(!bBorderless);\n'),
    (C + 'ScreenProfile.cpp',
     '\t\t\t\tmb.pString = g_pProfileMgr->GetCurrentProfile()->m_sFriendlyName.c_str();\n',
     '\t\t\t\tstatic wchar_t s_wszFree[MAX_PROFILENAME_LEN];\n'
     '\t\t\t\tconst std::wstring sBase = g_pProfileMgr->GetCurrentProfile()->m_sFriendlyName.c_str();\n'
     '\t\t\t\tfor (int nTry = 1; nTry < 100; ++nTry)\n'
     '\t\t\t\t{\n'
     '\t\t\t\t\tif (nTry == 1)\n'
     '\t\t\t\t\t\tLTStrCpy(s_wszFree, sBase.c_str(), LTARRAYSIZE(s_wszFree));\n'
     '\t\t\t\t\telse\n'
     '\t\t\t\t\t\tLTSNPrintF(s_wszFree, LTARRAYSIZE(s_wszFree), L"%s %d", sBase.substr(0, 11).c_str(), nTry);\n'
     '\t\t\t\t\tProfileArray::iterator it = m_ProfileList.begin();\n'
     '\t\t\t\t\twhile (it != m_ProfileList.end() && !LTStrIEquals(it->m_sFriendlyName.c_str(), s_wszFree))\n'
     '\t\t\t\t\t\t++it;\n'
     '\t\t\t\t\tif (it == m_ProfileList.end())\n'
     '\t\t\t\t\t\tbreak;\n'
     '\t\t\t\t}\n'
     '\t\t\t\tmb.pString = s_wszFree;\n'),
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
