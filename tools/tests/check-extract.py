"""After t62-k13.ps1: compare the files extracted on the Amiga (read from
the live winuae/filemanager.adf) with the originals in zip-expected/, and
check that the damaged archives left nothing in ZipTest/sub.

Run: python -I check-extract.py   (exit code 1 on any mismatch)
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ADF = os.path.join(HERE, '..', '..', '..', 'winuae', 'filemanager.adf')
EXP = os.path.join(HERE, 'zip-expected', 'deflate')

d = open(ADF, 'rb').read()


def blk(n):
    return d[n * 512:(n + 1) * 512]


def lng(b, o):
    return struct.unpack('>l', b[o:o + 4])[0]


def name(b):
    return b[433:433 + b[432]].decode('latin1')


def children(n):
    b, out = blk(n), {}
    for i in range(72):  # OFS hash table
        h = lng(b, 24 + 4 * i)
        while h:
            out[name(blk(h)).lower()] = h
            h = lng(blk(h), 496)
    return out


def lookup(path):
    n = 880  # root block
    for part in path.split('/'):
        n = children(n).get(part.lower())
        if n is None:
            return None
    return n


def content(n):
    e = blk(n)
    size, k, out = lng(e, 324), lng(e, 16), b''
    while k and len(out) < size:  # OFS data blocks: 24-byte header
        db = blk(k)
        out += db[24:24 + lng(db, 12)]
        k = lng(db, 16)
    return out[:size]


bad = 0
checks = [('ZipTest/Out/dynamic.txt', 'dynamic.txt')] + [
    ('ZipTest/' + f, f) for f in ('dynamic.txt', 'empty.txt', 'fixed.txt',
                                  'longdist.bin', 'random.bin', 'sub/nested.txt')]
for adf_path, exp in checks:
    n = lookup(adf_path)
    want = open(os.path.join(EXP, exp), 'rb').read()
    ok = n is not None and content(n) == want
    bad += not ok
    print('OK ' if ok else 'BAD', adf_path)
left = sorted(children(lookup('ZipTest/sub')))
ok = left == ['nested.txt']
bad += not ok
print('OK ' if ok else 'BAD', 'ZipTest/sub holds only', left)
sys.exit(1 if bad else 0)
