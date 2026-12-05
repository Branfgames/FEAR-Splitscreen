"""Let player 1's world model aim and lean on the client. Usage: python -I patch_pose.py <source tree>

Stock gives the local player's world model no aim tracker or lean controller, because only other
people would ever see it. In splitscreen player 2 does. SplitSeatClient.inl drives both models.
"""
import os
import sys

rel = 'Game/ClientShellDLL/CharacterFX.cpp'
old = ('\t// Local clients track through the player body...\n'
       '\tif( bIsLocalClient )\n'
       '\t\treturn;\n')
new = ('\t// Local clients track through the player body...\n'
       '\t// Splitscreen: but the other local player sees this model, so in single player it needs its own.\n'
       '\tif( bIsLocalClient && IsMultiplayerGameClient( ))\n'
       '\t\treturn;\n')

path = os.path.join(sys.argv[1], rel)
with open(path, 'rb') as f:
    data = f.read()
nl = b'\r\n' if b'\r\n' in data else b'\n'
o, n = [s.encode('latin-1').replace(b'\n', nl) for s in (old, new)]
if data.count(n) == 1:
    print('already', rel)
    raise SystemExit(0)
if data.count(o) != 1:
    raise SystemExit('%s: %d matches' % (rel, data.count(o)))
with open(path, 'wb') as f:
    f.write(data.replace(o, n))
print('pose patched')
