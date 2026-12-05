"""Campaign scripting that assumes one player. Usage: python -I patch_campaign.py <source tree>

A level's TELEPORT message to player 1 (a TeleportPoint or a position) takes player 2 along, placed
beside player 1 as a regroup does (SplitCampaignServer.inl). Scenes and rides already hand player 2
back to player 1 when they end (SplitSeatClient.inl).
"""
import os
import sys

S = 'Game/ObjectDLL/'
EDITS = [
    (S + 'PlayerObj.h',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n',
     '\tbool IsSplitSeat() const { return m_nSplitSeat != 0; }\n'
     '\tvoid SplitFollowTeleport(const char* pszHow);\t// SplitCampaignServer.inl\n', 1),
    (S + 'PlayerObj.cpp',
     '\tTeleport( vPos, rRot );\n}\n\nvoid CPlayerObj::HandleTeleport(const LTVector& vPos)\n{\n'
     '\tCCharacter::HandleTeleport( vPos );\n}\n',
     '\tTeleport( vPos, rRot );\n\tSplitFollowTeleport( "point" );\n}\n\n'
     'void CPlayerObj::HandleTeleport(const LTVector& vPos)\n{\n'
     '\tCCharacter::HandleTeleport( vPos );\n\tSplitFollowTeleport( "position" );\n}\n', 1),
]

files = {}
for rel, old, new, count in EDITS:
    if rel not in files:
        with open(os.path.join(sys.argv[1], rel), 'rb') as f:
            raw = f.read().decode('latin-1')
        if 'SplitFollowTeleport' in raw:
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
print('campaign patched')
