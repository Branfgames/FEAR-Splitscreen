"""Minimal syntax and ABI edits so the 1.08 SDK works when built with MSVC 14.x. No behaviour change.

Each edit must match an exact number of times, so an unknown SDK version fails loudly.
Usage: python -I port_vc143.py <source tree>
"""
import os
import sys

EDITS = [
    # C++11 reads "x"MACRO as a user-defined literal; a space restores concatenation.
    ('Game/ClientFxDLL/dynalightfx.cpp', b'*."RESEXT_TEXTUREANIM', b'*." RESEXT_TEXTUREANIM', 2),
    ('Game/ObjectDLL/AI.cpp', b'"."RESEXT_MATERIAL', b'"." RESEXT_MATERIAL', 2),
    ('Game/ObjectDLL/ServerSpecialFX.cpp', b'*."RESEXT_EFFECT_PACKED', b'*." RESEXT_EFFECT_PACKED', 1),
    # VC 7.1 accepted an empty wide character constant as NUL.
    ('Game/ClientShellDLL/HUDChatInput.cpp',
     b"m_szChatHistory[i][0] = L'';", b"m_szChatHistory[i][0] = L'\\0';", 1),
    # ABI: std::string is 28 bytes in VC 7.1 and 24 in VC 14.x. These are the places one crosses
    # between the game DLLs and the engine. Without this, the main menu crashes in MSVCP71.
    ('engine/sdk/inc/igamespy.h', b'#include <string>', b'#include "LTVC71String.h"', 1),
    ('engine/sdk/inc/igamespy.h', b'std::string', b'LTVC71String', 5),
    ('engine/sdk/inc/iltcontenttransfernotification.h',
     b'class ILTContentTransferNotification',
     b'#include "LTVC71String.h"\r\nclass ILTContentTransferNotification', 1),
    ('engine/sdk/inc/iltcontenttransfernotification.h',
     b'const std::string& strFilename', b'const LTVC71String& strFilename', 4),
    ('Game/ClientShellDLL/ClientConnectionMgr.h',
     b'const std::string& strFilename', b'const LTVC71String& strFilename', 2),
    ('Game/ClientShellDLL/ClientConnectionMgr.cpp',
     b'const std::string& strFilename', b'const LTVC71String& strFilename', 2),
    ('Game/ObjectDLL/ServerConnectionMgr.cpp',
     b'const std::string& strFilename', b'const LTVC71String& strFilename', 4),
]

root = sys.argv[1]
for rel, old, new, want in EDITS:
    path = os.path.join(root, rel)
    with open(path, 'rb') as f:
        data = f.read()
    # 'new' may contain 'old' (an insertion), so test for it first.
    if data.count(new) == want and (old in new or data.count(old) == 0):
        print('already', rel)
        continue
    if data.count(old) != want:
        raise SystemExit('%s: expected %d matches, found %d' % (rel, want, data.count(old)))
    with open(path, 'wb') as f:
        f.write(data.replace(old, new))
    print('patched', rel)
