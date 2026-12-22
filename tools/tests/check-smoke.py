"""After t72.ps1: check the smoke pass on a floppy image.

  python -I check-smoke.py ..\\..\\..\\winuae\\filemanager-060.adf

ZipTest/dynamic.txt (extracted from deflate.zip) and FILEMANAGER:dynamic.txt
(its copy) must equal the original, and ZipTest/dynamic.txt must carry the
s and p bits set by the attribute step. Exit code 1 on any mismatch.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
d = open(sys.argv[1], 'rb').read()
want = open(os.path.join(HERE, 'zip-expected', 'deflate', 'dynamic.txt'), 'rb').read()


def blk(n):
    return d[n * 512:(n + 1) * 512]


def lng(b, o):
    return struct.unpack('>l', b[o:o + 4])[0]


def lookup(path):
    n = 880
    for part in path.split('/'):
        b, found = blk(n), None
        for i in range(72):
            h = lng(b, 24 + 4 * i)
            while h and not found:
                hb = blk(h)
                if hb[433:433 + hb[432]].decode('latin1').lower() == part.lower():
                    found = h
                h = lng(hb, 496)
        if not found:
            return None
        n = found
    return n


def content(n):
    e = blk(n)
    size, k, out = lng(e, 324), lng(e, 16), b''
    while k and len(out) < size:
        db = blk(k)
        out += db[24:24 + lng(db, 12)]
        k = lng(db, 16)
    return out[:size]


bad = 0
for path in ('ZipTest/dynamic.txt', 'dynamic.txt'):
    n = lookup(path)
    ok = n is not None and content(n) == want
    bad += not ok
    print('OK ' if ok else 'BAD', path, 'bytes')
n = lookup('ZipTest/dynamic.txt')
prot = lng(blk(n), 320) if n else 0
ok = n is not None and prot & 0x40 and prot & 0x20  # s and p set
bad += not ok
print('OK ' if ok else 'BAD', 'ZipTest/dynamic.txt protection %02x (s+p wanted)' % (prot & 0xFF))
sys.exit(1 if bad else 0)
