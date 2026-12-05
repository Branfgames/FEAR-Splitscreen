"""Assemble the release zip from the release build (rebuild.cmd release) and tools/release/.
Usage: python -I make_release.py
Writes release/package/FEAR-Splitscreen-<version>/ and release/FEAR-Splitscreen-<version>.zip, then
prints every file in the zip with its size and SHA-256 (for the owner's review before any sharing).
"""
import hashlib
import os
import shutil
import sys
import zipfile

VERSION = '0.1.1'
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.abspath(os.path.join(HERE, '..'))
NAME = 'FEAR-Splitscreen-' + VERSION
DLLS = ['GameClient.dll', 'GameServer.dll', 'ClientFx.fxd']
# Drop-in package (0.1.1, owner's choice after Nexus quarantined the 0.1.0 installer, whose
# Install.cmd ran PowerShell with -ExecutionPolicy Bypass): the zip's root goes into the game folder.
# No PowerShell, no installer. (source name in tools/release, name in the zip)
TEXT = [('README.txt', 'FEAR Splitscreen README.txt'),
        ('Play FEAR Splitscreen.bat', 'Play FEAR Splitscreen.bat')]


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest().upper()


def main():
    built = os.path.join(WORK, 'release', 'SplitScreen')
    build_dll = os.path.join(WORK, 'build-release', 'bin', 'GameClient.dll')
    if not os.path.exists(build_dll):
        sys.exit('no release build: run rebuild.cmd release first')
    out = os.path.join(WORK, 'release', 'package', NAME)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(os.path.join(out, 'SplitScreen'))
    for n in DLLS:
        src = os.path.join(built, n)
        # Only the release build: it must be the one build-release made.
        if sha256(src) != sha256(os.path.join(WORK, 'build-release', 'bin', n)):
            sys.exit('%s differs from build-release\\bin: rebuild' % n)
        shutil.copy2(src, os.path.join(out, 'SplitScreen', n))
    for src_name, out_name in TEXT:
        with open(os.path.join(HERE, 'release', src_name), 'rb') as f:
            data = f.read().replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
        with open(os.path.join(out, out_name), 'wb') as f:
            f.write(data)
    files = sorted(os.path.relpath(os.path.join(b, n), out)
                   for b, _, ns in os.walk(out) for n in ns)
    zpath = os.path.join(WORK, 'release', NAME + '.zip')
    with zipfile.ZipFile(zpath, 'w', zipfile.ZIP_DEFLATED) as z:
        for rel in files:
            z.write(os.path.join(out, rel), rel.replace('\\', '/'))
    print('zip: %s (%d bytes, SHA-256 %s)' % (zpath, os.path.getsize(zpath), sha256(zpath)))
    for rel in files:
        p = os.path.join(out, rel)
        print('  %-28s %9d  %s' % (rel, os.path.getsize(p), sha256(p)))


if __name__ == '__main__':
    main()
