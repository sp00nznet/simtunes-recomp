#!/usr/bin/env python3
"""unpack.py IMAGE [GAMEDIR]: copy the SIMTUNES folder out of an image of the disc.

IMAGE is the CUE of a BIN/CUE image, or an ISO. Only the disc's own files are
written, and SIMTUNES.EXE last, so an unfinished copy is not taken for a whole one.
"""
import os
import re
import sys

_PC = os.environ.get('PCRECOMP') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'pcrecomp')
sys.path.insert(0, os.path.join(_PC, 'tools', 'assets'))
from iso_peek import Reader, walk                           # noqa: E402

SECTOR = 2352


class BinReader:
    """iso_peek's Reader on a raw BIN: 2352-byte sectors (mode 1, or mode 2 form 1) holding 2048 of data."""

    def __init__(self, path, mode):
        self.fh, self.head = open(path, 'rb'), 24 if 'MODE2' in mode else 16

    def read(self, off, size):
        first, last = off // 2048, (off + size + 2047) // 2048
        self.fh.seek(first * SECTOR)
        raw = self.fh.read((last - first) * SECTOR)
        data = b''.join(raw[i + self.head:i + self.head + 2048] for i in range(0, len(raw), SECTOR))
        return data[off - first * 2048:][:size]


def open_image(path):
    if not path.lower().endswith('.cue'):
        return Reader(path)
    cue = open(path, encoding='utf-8', errors='replace').read()
    f, t = re.search(r'FILE\s+"?([^"\n]+?)"?\s+\w+\s*\n', cue), re.search(r'TRACK\s+\d+\s+(MODE\S+)', cue)
    if not f or not t:
        sys.exit('unpack: %s has no data track' % path)
    bin_ = os.path.join(os.path.dirname(path), os.path.basename(f[1].replace('\\', '/')))
    return Reader(bin_) if t[1].endswith('/2048') else BinReader(bin_, t[1])


def main():
    src, game = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else 'game'
    r = open_image(src)
    files = [(p.split('/')[1:], o, s) for p, o, s in walk(r) if p.upper().startswith('SIMTUNES/')]
    if ['SIMTUNES.EXE'] not in [[x.upper() for x in p] for p, _, _ in files]:
        sys.exit('unpack: %s is not the SimTunes disc (no SIMTUNES\\SIMTUNES.EXE)' % src)
    for parts, off, size in sorted(files, key=lambda f: f[0][-1].upper() == 'SIMTUNES.EXE'):
        if '..' in parts or any(c in x for x in parts for c in ':\\'):
            continue
        data = r.read(off, size)
        if len(data) != size:
            sys.exit('unpack: %s ends inside %s' % (src, '/'.join(parts)))
        path = os.path.join(game, *parts)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(data)
    print('%d files copied to %s' % (len(files), game))


if __name__ == '__main__':
    main()
