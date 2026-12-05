"""Unpack the F.E.A.R. 1.08 Public Tools installer as data. Nothing from it is executed.

python -I extract_publictools.py <installer>                  list only
python -I extract_publictools.py <installer> --out <dir>      extract into an empty dir

Format reference: the InstallShield 6+ cabinet layout documented by the Unshield project.
"""
import argparse
import collections
import hashlib
import os
import re
import shutil
import struct
import zlib

EXPECTED = '11aaa4128528403f7bc9ea5119c68051c62b92a99e6411dfd749af55e9b19df8'
SPLIT, OBFUSCATED, COMPRESSED, INVALID = 1, 2, 4, 8
LINK_PREV = 1
MAX_FILE = 2 * 1024 ** 3
MAX_TOTAL = 8 * 1024 ** 3
RESERVED = re.compile(r'^(con|prn|aux|nul|com\d|lpt\d)(\..*)?$', re.I)

File = collections.namedtuple(
    'File', 'index flags size packed offset md5 name folder prev link volume')


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def overlay(f, total):
    f.seek(0x3C)
    pe = struct.unpack('<I', f.read(4))[0]
    f.seek(pe + 6)
    count = struct.unpack('<H', f.read(2))[0]
    f.seek(pe + 20)
    opt = struct.unpack('<H', f.read(2))[0]
    f.seek(pe + 24 + opt)
    end = 0
    for _ in range(count):
        size, ptr = struct.unpack_from('<II', f.read(40), 16)
        end = max(end, size + ptr)
    f.seek(end)

    def field():
        out = bytearray()
        while len(out) < 1024:
            c = f.read(1)
            if c in (b'', b'\0'):
                return out.decode('latin-1')
            out += c
        raise ValueError('bad overlay field')

    entries = {}
    while f.tell() < total:
        name, _rel, _ver, size = [field() for _ in range(4)]
        size = int(size)
        if f.tell() + size > total:
            raise ValueError('overlay entry past end')
        entries[name.lower()] = (f.tell(), size)
        f.seek(size, 1)
    return entries


def parse_header(h):
    sig, version, _info, cd, _cds = struct.unpack_from('<4sIIII', h, 0)
    if sig != b'ISc(' or version >> 24 != 1 or ((version >> 12) & 15) < 6:
        raise ValueError('unsupported cabinet version 0x%x' % version)
    fto = cd + struct.unpack_from('<I', h, cd + 0x0C)[0]
    dir_count = struct.unpack_from('<I', h, cd + 0x1C)[0]
    file_count, fto2 = struct.unpack_from('<II', h, cd + 0x28)

    def text(rel):
        at = fto + rel
        return h[at:h.index(b'\0', at)].decode('cp1252', 'replace')

    dirs = [text(o) for o in struct.unpack_from('<%dI' % dir_count, h, fto)]
    files = []
    for i in range(file_count):
        v = struct.unpack_from('<HQQQ16s16xIH12xIIBH', h, fto + fto2 + i * 0x57)
        flags, size, packed, off, md5, name, di, prev, _next, link, vol = v
        if flags & INVALID or not name or not off:
            continue
        files.append(File(i, flags, size, packed, off, md5, text(name),
                          dirs[di], prev, link, vol))
    return files


def raw_bytes(f, entries, item):
    """Return the stored bytes of one file, joined across volumes when split."""
    left = item.size if not item.flags & COMPRESSED else item.packed
    vol = item.volume
    parts = []
    while left:
        base, length = entries['data%d.cab' % vol]
        f.seek(base + 20)
        v = struct.unpack('<16I', f.read(64))
        first, last = v[2], v[3]
        start, avail = item.offset, left
        if item.flags & SPLIT:
            if item.index == last and v[10] != 0x7FFFFFFF:
                start = v[10] | v[11] << 32
                avail = (v[14] | v[15] << 32) if item.flags & COMPRESSED else (v[12] | v[13] << 32)
            elif item.index == first:
                start = v[4] | v[5] << 32
                avail = (v[8] | v[9] << 32) if item.flags & COMPRESSED else (v[6] | v[7] << 32)
        n = min(left, avail)
        if not n or start + n > length:
            raise ValueError('bad extent for %s' % item.name)
        f.seek(base + start)
        parts.append(f.read(n))
        left -= n
        vol += 1
    data = b''.join(parts)
    if item.flags & OBFUSCATED:
        data = bytes((((b ^ 0xD5) >> 2 | ((b ^ 0xD5) & 3) << 6) - i % 0x47) & 0xFF
                     for i, b in enumerate(data))
    return data


def unpack(data, item):
    if not item.flags & COMPRESSED:
        return data
    out = bytearray()
    pos = 0
    while pos < len(data):
        n = struct.unpack_from('<H', data, pos)[0]
        pos += 2
        out += zlib.decompressobj(-15).decompress(data[pos:pos + n] + b'\0', 1 << 24)
        pos += n
        if len(out) > item.size:
            raise ValueError('output too large for %s' % item.name)
    return bytes(out)


def safe_path(root, folder, name):
    parts = [p for p in re.split(r'[\\/]+', folder + '\\' + name) if p]
    clean = []
    for p in parts:
        p = re.sub(r'[<>:"|?*\x00-\x1f]', '_', p).rstrip(' .')
        if not p or RESERVED.match(p):
            p = '_' + p
        clean.append(p)
    dest = os.path.abspath(os.path.join(root, *clean))
    if os.path.commonpath([root, dest]) != root:
        raise ValueError('path escapes output: %r %r' % (folder, name))
    return dest


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('installer')
    ap.add_argument('--out')
    args = ap.parse_args()
    if sha256(args.installer) != EXPECTED:
        raise SystemExit('installer hash differs from the triaged one')

    with open(args.installer, 'rb') as f:
        entries = overlay(f, os.path.getsize(args.installer))
        base, length = entries['data1.hdr']
        f.seek(base)
        files = parse_header(f.read(length))
        total = sum(x.size for x in files)
        print('files=%d linked=%d split=%d bytes=%d' % (
            len(files), sum(1 for x in files if x.link & LINK_PREV),
            sum(1 for x in files if x.flags & SPLIT), total))

        if not args.out:
            groups = collections.defaultdict(lambda: [0, 0])
            for x in files:
                key = '\\'.join(x.folder.split('\\')[:4])
                groups[key][0] += 1
                groups[key][1] += x.size
            for key in sorted(groups)[:90]:
                print('%6d %12d  %s' % (groups[key][0], groups[key][1], key))
            kinds = collections.Counter(os.path.splitext(x.name)[1].lower() for x in files)
            print('extensions', kinds.most_common(30))
            for x in files:
                if re.search(r'(eula|licen[cs]e|\.sln$|GameClientShell\.cpp|shared_crc\.lib)', x.name, re.I):
                    print('  ', x.folder, '|', x.name, x.size)
            return

        if total > MAX_TOTAL or any(x.size > MAX_FILE for x in files):
            raise SystemExit('size cap exceeded')
        root = os.path.abspath(args.out)
        if os.listdir(root):
            raise SystemExit('output dir is not empty')
        if shutil.disk_usage(root).free < total + 5 * 1024 ** 3:
            raise SystemExit('not enough free space')

        by_index = {x.index: x for x in files}
        ok, failed, clashes = 0, [], 0
        for x in files:
            try:
                src = x
                seen = set()
                while src.link & LINK_PREV:
                    if src.index in seen:
                        raise ValueError('link loop')
                    seen.add(src.index)
                    src = by_index[src.prev]
                data = unpack(raw_bytes(f, entries, src), src)
                if len(data) != src.size or hashlib.md5(data).digest() != src.md5:
                    raise ValueError('size or md5 mismatch')
                dest = safe_path(root, x.folder, x.name)
                if os.path.exists(dest):
                    with open(dest, 'rb') as old:
                        if old.read() == data:
                            ok += 1
                            continue
                    clashes += 1
                    dest += '.variant%d' % x.index
                os.makedirs(os.path.dirname(dest), exist_ok=True)
                with open(dest, 'xb') as out:
                    out.write(data)
                ok += 1
            except (ValueError, KeyError, OSError, zlib.error) as e:
                failed.append((x.folder, x.name, repr(e)))
        print('verified=%d failed=%d name_clashes=%d' % (ok, len(failed), clashes))
        for row in failed[:20]:
            print(' FAIL', row)
        if failed:
            raise SystemExit(1)


if __name__ == '__main__':
    main()
