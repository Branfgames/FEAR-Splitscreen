"""A HUD in each player's view. Usage: python -I patch_hud.py <source tree>

1. While the screen is split, the HUD lays itself out for one view (CInterfaceResMgr's scale and
   screen size, inside CHUDMgr only). Player 1's view starts at the top left in both layouts, so
   player 1's stock HUD lands in their view.
2. Player 2 has their own copies of the stock health, armor, ammo, grenade and medkit items
   (SplitHUD.inl), drawn into player 2's view. While they run, CPlayerStats answers with player 2's
   numbers (SplitStats.h).
"""
import os
import sys

C = 'Game/ClientShellDLL/'
EDITS = [
    # 1. The HUD's view of the screen.
    (C + 'InterfaceResMgr.h',
     '    const float\t\t\tGetXRatio() const       { return m_vfScale.x; }',
     '    const float\t\t\tGetXRatio() const       { return g_SplitHUD.bInScope ? g_SplitHUD.vScale.x : m_vfScale.x; }', 1),
    (C + 'InterfaceResMgr.h',
     '    const float\t\t\tGetYRatio() const\t\t{ return m_vfScale.y; }',
     '    const float\t\t\tGetYRatio() const\t\t{ return g_SplitHUD.bInScope ? g_SplitHUD.vScale.y : m_vfScale.y; }', 1),
    (C + 'InterfaceResMgr.h',
     '\tif (m_dwScreenWidth == 0)\n\t\tScreenDimsChanged();\n\treturn m_dwScreenWidth;',
     '\tif (m_dwScreenWidth == 0)\n\t\tScreenDimsChanged();\n'
     '\treturn g_SplitHUD.bInScope ? g_SplitHUD.nWidth : m_dwScreenWidth;', 1),
    (C + 'InterfaceResMgr.h',
     '\tif (m_dwScreenHeight == 0)\n\t\tScreenDimsChanged();\n\treturn m_dwScreenHeight;',
     '\tif (m_dwScreenHeight == 0)\n\t\tScreenDimsChanged();\n'
     '\treturn g_SplitHUD.bInScope ? g_SplitHUD.nHeight : m_dwScreenHeight;', 1),
    (C + 'InterfaceResMgr.h',
     '\tconst LTVector2\t\tGetScreenScale() const\t{ return m_vfScale; }',
     '\tconst LTVector2\t\tGetScreenScale() const\t{ return g_SplitHUD.bInScope ? g_SplitHUD.vScale : m_vfScale; }', 1),
    (C + 'InterfaceResMgr.h',
     'class CInterfaceResMgr\n',
     '#include "SplitHUDScale.h"\n\nclass CInterfaceResMgr\n', 1),

    # The helpers that scale layout positions read the scale directly: through the accessors.
    (C + 'InterfaceResMgr.cpp',
     'if (m_dwScreenWidth == 640 && m_dwScreenHeight == USABLE_HEIGHT_I)',
     'if (!g_SplitHUD.bInScope && m_dwScreenWidth == 640 && m_dwScreenHeight == USABLE_HEIGHT_I)', 3),
    (C + 'InterfaceResMgr.cpp',
     '(float)x * m_vfScale.x, (float)y * m_vfScale.y',
     '(float)x * GetXRatio(), (float)y * GetYRatio()', 1),
    (C + 'InterfaceResMgr.cpp',
     'pos.x = int32(m_vfScale.x * float(pos.x) );',
     'pos.x = int32(GetXRatio() * float(pos.x) );', 1),
    (C + 'InterfaceResMgr.cpp',
     'pos.y = int32(m_vfScale.y * float(pos.y) );',
     'pos.y = int32(GetYRatio() * float(pos.y) );', 1),
    (C + 'InterfaceResMgr.cpp', '* m_vfScale.x );', '* GetXRatio() );', 2),
    (C + 'InterfaceResMgr.cpp', '* m_vfScale.y );', '* GetYRatio() );', 2),
    (C + 'HUDMgr.cpp',
     'void CHUDMgr::Render( EHUDRenderLayer eHUDRenderLayer )\n{\n',
     'void CHUDMgr::Render( EHUDRenderLayer eHUDRenderLayer )\n{\n\tSplitHUDScope cSplitScope;\n', 1),
    (C + 'HUDMgr.cpp',
     'void CHUDMgr::Update()\n{\n',
     'void CHUDMgr::Update()\n{\n\tSplitHUDScope cSplitScope;\n', 1),
    (C + 'HUDMgr.cpp',
     'void CHUDMgr::ScreenDimsChanged()\n{\n',
     'void CHUDMgr::ScreenDimsChanged()\n{\n\tSplitHUDScope cSplitScope;\n', 1),
    (C + 'HUDMgr.cpp',
     'void CHUDMgr::UpdateLayout()\n{\n',
     'void CHUDMgr::UpdateLayout()\n{\n\tSplitHUDScope cSplitScope;\n', 1),

    # Messages, transmissions and subtitles are placed when they are added, from message handling
    # outside CHUDMgr: lay them out for the view too.
    (C + 'HUDMessageQueue.cpp',
     'void CHUDMessageQueue::AddMessage(MsgCreate &fmt, bool bHistoryOnly)\n{\n',
     'void CHUDMessageQueue::AddMessage(MsgCreate &fmt, bool bHistoryOnly)\n{\n\tSplitHUDScope cSplitScope;\n', 1),
    (C + 'HUDTransmission.cpp',
     'void CHUDTransmission::Show(const wchar_t *pszString)\n{\n',
     'void CHUDTransmission::Show(const wchar_t *pszString)\n{\n\tSplitHUDScope cSplitScope;\n', 1),
    (C + 'HUDSubtitles.cpp',
     'bool CHUDSubtitles::Show(const char* szStringId, LTVector vSpeakerPos, float fRadius, float fDuration, bool bSubtitlePriority)\n{\n',
     'bool CHUDSubtitles::Show(const char* szStringId, LTVector vSpeakerPos, float fRadius, float fDuration, bool bSubtitlePriority)\n{\n\tSplitHUDScope cSplitScope;\n'
     '\t// Couch-sized subtitles (SplitSubtitles.h), applied per subtitle so a changed option takes effect.\n'
     '\tconst uint32 nSplitBase = g_pLayoutDB->GetInt32(m_hLayout,"TextSize");\n'
     '\tconst uint32 nSplitWant = SplitSubtitleHeight(nSplitBase);\n'
     '\tif (m_sTextFont.m_nHeight != nSplitWant)\n'
     '\t{\n'
     '\t\tm_sTextFont.m_nHeight = nSplitWant;\n'
     '\t\tm_Text.SetFont(m_sTextFont);\n'
     '\t}\n', 1),
    (C + 'HUDSubtitles.cpp',
     '\tuint32 y = (uint32)((float)pos.y * vfScale.y);\n',
     '\tuint32 y = (uint32)((float)pos.y * vfScale.y);\n'
     '\ty -= SplitSubtitleRise(m_sTextFont.m_nHeight, m_nMaxLines, y);\n', 1),
    (C + 'HUDSubtitles.cpp',
     '\tfloat y = (float)m_vBasePos.y * vfScale.y;\n',
     '\tfloat y = (float)m_vBasePos.y * vfScale.y;\n'
     '\ty -= (float)SplitSubtitleRise(m_sTextFont.m_nHeight, m_nMaxLines, (uint32)y);\n', 1),
    (C + 'HUDSubtitles.cpp',
     '#include "HUDSubtitles.h"\n',
     '#include "HUDSubtitles.h"\n#include "SplitSubtitles.h"\n', 1),
    # Level-scripted tips ("credits"): in player 1's view like the other shared text, not across both.
    (C + 'Credits.cpp', 'void Credits::Update()\n{\n', 'void Credits::Update()\n{\n\tSplitHUDScope cSplitScope;\n', 1),
    (C + 'Credits.cpp', 'void Credits::Render()\n{\n', 'void Credits::Render()\n{\n\tSplitHUDScope cSplitScope;\n', 1),
    (C + 'Credits.cpp', 'void Credits::Start(HRECORD hOrder)\n{\n', 'void Credits::Start(HRECORD hOrder)\n{\n\tSplitHUDScope cSplitScope;\n', 1),
    # Boosters are shared: player 1's health item announces the new maximum, player 2's copy doesn't.
    (C + 'HUDHealth.cpp',
     '\t\tg_pGameMsgs->AddMessage("HUD_HealthMax",kMsgDefault);',
     '\t\tif (!g_pSplitStats)\n\t\t\tg_pGameMsgs->AddMessage("HUD_HealthMax",kMsgDefault);', 1),
    # 2. Player 2's numbers.
    (C + 'PlayerStats.h',
     '\nclass CPlayerStats\n',
     '\n#include "SplitStats.h"\n\nclass CPlayerStats\n', 1),
    (C + 'PlayerStats.h',
     '\tuint32\t\tGetHealth()\t\t{ return m_nHealth;}',
     '\tuint32\t\tGetHealth()\t\t{ return g_pSplitStats ? g_pSplitStats->nHealth : m_nHealth;}', 1),
    (C + 'PlayerStats.h',
     '\tuint32\t\tGetMaxHealth()\t{ return m_nMaxHealth;}',
     '\tuint32\t\tGetMaxHealth()\t{ return g_pSplitStats ? g_pSplitStats->nMaxHealth : m_nMaxHealth;}', 1),
    (C + 'PlayerStats.h',
     '\tuint32\t\tGetArmor()\t\t{ return m_nArmor;}',
     '\tuint32\t\tGetArmor()\t\t{ return g_pSplitStats ? g_pSplitStats->nArmor : m_nArmor;}', 1),
    (C + 'PlayerStats.h',
     '\tuint32\t\tGetMaxArmor()\t{ return m_nMaxArmor;}',
     '\tuint32\t\tGetMaxArmor()\t{ return g_pSplitStats ? g_pSplitStats->nMaxArmor : m_nMaxArmor;}', 1),
    (C + 'PlayerStats.h',
     '\tHWEAPON\t\tGetCurrentWeaponRecord()\tconst { return m_hCurrentWeapon;}',
     '\tHWEAPON\t\tGetCurrentWeaponRecord()\tconst { return g_pSplitStats ? g_pSplitStats->hWeapon : m_hCurrentWeapon;}', 1),
    (C + 'PlayerStats.h',
     '\tHAMMO\t\tGetCurrentAmmoRecord()\t\tconst { return m_hCurrentAmmo;}',
     '\tHAMMO\t\tGetCurrentAmmoRecord()\t\tconst { return g_pSplitStats ? g_pSplitStats->hAmmo : m_hCurrentAmmo;}', 1),
    (C + 'PlayerStats.h',
     '\tHWEAPON\t\tGetCurrentGrenadeRecord()\tconst { return m_hCurrentGrenade;}',
     '\tHWEAPON\t\tGetCurrentGrenadeRecord()\tconst { return g_pSplitStats ? g_pSplitStats->hGrenade : m_hCurrentGrenade;}', 1),
    (C + 'PlayerStats.cpp',
     'uint32 CPlayerStats::GetAmmoCount( HAMMO hAmmo ) const\n{\n',
     'uint32 CPlayerStats::GetAmmoCount( HAMMO hAmmo ) const\n{\n'
     '\tif( g_pSplitStats )\n\t\treturn g_pSplitStats->AmmoCount( hAmmo );\n', 1),
    (C + 'PlayerStats.cpp',
     'uint32 CPlayerStats::GetCurrentAmmoCount()\n{\n',
     'uint32 CPlayerStats::GetCurrentAmmoCount()\n{\n'
     '\tif( g_pSplitStats )\n\t\treturn g_pSplitStats->nAmmoTotal;\n', 1),
    (C + 'PlayerStats.cpp',
     'uint8 CPlayerStats::GetGearCount( HGEAR hGear ) const\n{\n',
     'uint8 CPlayerStats::GetGearCount( HGEAR hGear ) const\n{\n'
     '\tif( g_pSplitStats )\n\t\treturn g_pSplitStats->GearCount( hGear );\n', 1),
    (C + 'PlayerStats.cpp',
     'bool CPlayerStats::HaveHadGear( HGEAR hGear ) const\n{\n',
     'bool CPlayerStats::HaveHadGear( HGEAR hGear ) const\n{\n'
     '\tif( g_pSplitStats )\n\t\treturn g_pSplitStats->GearCount( hGear ) > 0;\n', 1),

    # The clip and the "weapon is out" checks come from player 1's client weapon.
    (C + 'HUDAmmo.cpp',
     '\tint nAmmoInClip = pClientWeapon ? pClientWeapon->GetAmmoInClips() : 0;\n',
     '\tint nAmmoInClip = pClientWeapon ? pClientWeapon->GetAmmoInClips() : 0;\n'
     '\tif (g_pSplitStats)\n\t\tnAmmoInClip = g_pSplitStats->nClip;\n', 1),
    (C + 'HUDAmmo.cpp',
     '\tif (!pClientWeapon || !bWeaponsEnabled) return;\n\n\tif (!m_bDraw || pClientWeapon->GetState() == W_DESELECT) return;\n',
     '\tif (g_pSplitStats)\n\t{\n\t\tif (!m_bDraw || !g_pSplitStats->bWeaponReady) return;\n\t}\n'
     '\telse\n\t{\n\tif (!pClientWeapon || !bWeaponsEnabled) return;\n\n'
     '\tif (!m_bDraw || pClientWeapon->GetState() == W_DESELECT) return;\n\t}\n', 1),
    (C + 'HUDGrenade.cpp',
     '\tif (!pClientWeapon || !bWeaponsEnabled) return;\n\n\tif (!m_bDraw || pClientWeapon->GetState() == W_DESELECT) return;\n',
     '\tif (g_pSplitStats)\n\t{\n\t\tif (!m_bDraw) return;\n\t}\n'
     '\telse\n\t{\n\tif (!pClientWeapon || !bWeaponsEnabled) return;\n\n'
     '\tif (!m_bDraw || pClientWeapon->GetState() == W_DESELECT) return;\n\t}\n', 1),
]

files = {}
for rel, old, new, count in EDITS:
    if rel not in files:
        with open(os.path.join(sys.argv[1], rel), 'rb') as f:
            raw = f.read().decode('latin-1')
        if 'g_SplitHUD' in raw or 'g_pSplitStats' in raw or 'SplitHUDScope' in raw:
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
print('hud patched')
