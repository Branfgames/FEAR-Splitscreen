"""Add the Splitscreen layout setting to Options > Display and save it in settings.cfg.

SplitLayout: 0 = top / bottom (default), 1 = side by side.
Usage: python -I patch_options.py <source tree>
"""
import os
import sys

C = 'Game/ClientShellDLL/'
EDITS = [
    (C + 'ScreenDisplay.h',
     '\tvoid\tCheckResolutionMemory();',
     '\tvoid\tCheckResolutionMemory();\n'
     '\tvirtual void GetHelpString(const char* szHelpId, uint16 nControlIndex, wchar_t *buffer, int bufLen);'),
    (C + 'ScreenDisplay.h',
     '\tCLTGUICycleCtrl\t\t\t\t\t*m_pHardwareCursor;',
     '\tCLTGUICycleCtrl\t\t\t\t\t*m_pHardwareCursor;\n'
     '\tCLTGUICycleCtrl\t\t\t\t\t*m_pSplitLayout;\n'
     '\tCLTGUICycleCtrl\t\t\t\t\t*m_pSubtitleSize;'),
    (C + 'ScreenDisplay.cpp',
     '\tm_pGamma\t\t\t= NULL;\n}',
     '\tm_pGamma\t\t\t= NULL;\n'
     '\tm_pSplitLayout\t\t= NULL;\n'
     '\tm_pSubtitleSize\t\t= NULL;\n}\n\n'
     'void CScreenDisplay::GetHelpString(const char* szHelpId, uint16 nControlIndex, wchar_t *buffer, int bufLen)\n'
     '{\n'
     '\tif (LTStrIEquals(szHelpId, "SplitScreen_Layout_Help"))\n'
     '\t\tLTStrCpy(buffer, L"Choose how the screen is divided between two players.", bufLen);\n'
     '\telse if (LTStrIEquals(szHelpId, "SplitScreen_Subtitle_Help"))\n'
     '\t\tLTStrCpy(buffer, L"Choose how big subtitles are. Large and Extra large are easier to read from a couch.", bufLen);\n'
     '\telse\n'
     '\t\tCBaseScreen::GetHelpString(szHelpId, nControlIndex, buffer, bufLen);\n'
     '}'),
    (C + 'ScreenDisplay.cpp',
     '\tSetupResolutionCtrl();\n\n\n\tCLTGUIToggle_create tcs;',
     '\tSetupResolutionCtrl();\n\n'
     '\tCLTGUICycleCtrl_create scc;\n'
     '\tscc.nHeaderWidth = kGap;\n'
     '\tscc.rnBaseRect.m_vMin.Init();\n'
     '\tscc.rnBaseRect.m_vMax = LTVector2n(kTotalWidth,g_pLayoutDB->GetInt32(m_hLayout,LDB_ScreenFontSize));\n'
     '\tscc.szHelpID = "SplitScreen_Layout_Help";\n'
     '\tm_pSplitLayout = AddCycle(L"Splitscreen",scc);\n'
     '\tm_pSplitLayout->AddString(L"Top / bottom");\n'
     '\tm_pSplitLayout->AddString(L"Side by side");\n\n'
     '\tscc.szHelpID = "SplitScreen_Subtitle_Help";\n'
     '\tm_pSubtitleSize = AddCycle(L"Subtitle size",scc);\n'
     '\tm_pSubtitleSize->AddString(L"Normal");\n'
     '\tm_pSubtitleSize->AddString(L"Large");\n'
     '\tm_pSubtitleSize->AddString(L"Extra large");\n\n'
     '\tCLTGUIToggle_create tcs;'),
    (C + 'ScreenDisplay.cpp',
     '        UpdateData(false);\n\n\t\tif( !CPerformanceMgr',
     '        UpdateData(false);\n'
     '\t\tm_pSplitLayout->SetSelIndex(GetConsoleInt("SplitLayout",0) == 1 ? 1 : 0);\n'
     '\t\tm_pSubtitleSize->SetSelIndex((uint8)LTCLAMP(GetConsoleInt("SplitSubtitleSize",1),0,2));\n\n'
     '\t\tif( !CPerformanceMgr'),
    (C + 'ScreenDisplay.cpp',
     '\t\t\tpProfile->ApplyDisplay();',
     '\t\t\tWriteConsoleInt("SplitLayout",m_pSplitLayout->GetSelIndex());\n'
     '\t\t\tWriteConsoleInt("SplitSubtitleSize",m_pSubtitleSize->GetSelIndex());\n'
     '\t\t\tpProfile->ApplyDisplay();'),
    # The screen has fixed positions for the frame, the warning and the gamma picture.
    # Make room for the extra row.
    (C + 'ScreenDisplay.cpp',
     '\tframeCs.rnBaseRect = g_pLayoutDB->GetRect(m_hLayout,LDB_ScreenFrameRect,0);',
     '\tframeCs.rnBaseRect = g_pLayoutDB->GetRect(m_hLayout,LDB_ScreenFrameRect,0);\n'
     '\tconst int32 kExtraRow = 2 * (g_pLayoutDB->GetInt32(m_hLayout,LDB_ScreenFontSize) + GetItemSpacing());\n'
     '\tframeCs.rnBaseRect.m_vMax.y += kExtraRow;'),
    (C + 'ScreenDisplay.cpp',
     '\timageCs.rnBaseRect = g_pLayoutDB->GetRect(m_hLayout,LDB_ScreenFrameRect,1);',
     '\timageCs.rnBaseRect = g_pLayoutDB->GetRect(m_hLayout,LDB_ScreenFrameRect,1);\n'
     '\timageCs.rnBaseRect.m_vMin.y += kExtraRow;\n'
     '\timageCs.rnBaseRect.m_vMax.y += kExtraRow;'),
    (C + 'ScreenDisplay.cpp',
     '\tcs.rnBaseRect = g_pLayoutDB->GetRect(m_hLayout,LDB_ScreenFrameRect,2);',
     '\tcs.rnBaseRect = g_pLayoutDB->GetRect(m_hLayout,LDB_ScreenFrameRect,2);\n'
     '\tcs.rnBaseRect.m_vMin.y += kExtraRow;\n'
     '\tcs.rnBaseRect.m_vMax.y += kExtraRow;'),
    (C + 'ProfileMgr.cpp',
     '\t\t\t\t\t\t\t\t\t"DisableSound" };',
     '\t\t\t\t\t\t\t\t\t"DisableSound",\n'
     '\t\t\t\t\t\t\t\t\t"SplitLayout",\n'
     '\t\t\t\t\t\t\t\t\t"SplitSubtitleSize" };'),
    (C + 'ProfileMgr.cpp',
     'void SaveSettings()\n{',
     'void SaveSettings()\n{\n'
     '\t// A variable has to exist before WriteConfigFileFields can save it.\n'
     '\tWriteConsoleInt("SplitLayout", GetConsoleInt("SplitLayout", 0));\n'
     '\tWriteConsoleInt("SplitSubtitleSize", GetConsoleInt("SplitSubtitleSize", 1));\n'),
    (C + 'ScreenMgr.cpp',
     'bool CScreenMgr::UpdateInterfaceSFX()\n{',
     '#include "SplitTestMenu.h"\n'
     'bool CScreenMgr::UpdateInterfaceSFX()\n{\n'
     '\tSplitTestMenu::Update(this);'),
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
        raise SystemExit('%s: %d matches for %r' % (rel, data.count(o), old[:70]))
    with open(path, 'wb') as f:
        f.write(data.replace(o, n))
    print('patched', rel)
