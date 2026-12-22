"""After the 6.3 pack test: validate an archive the Amiga created.

Reads FILEMANAGER:<archive> from the live winuae/filemanager.adf, runs
Python's zipfile integrity test on it, and compares every entry with the
source file of the same path on the floppy (bytes and protection bits).
With --extracted DIR also compares the archive's files with DIR/<path> on
the floppy (the round trip back out of the archive).

Run: python -I check-pack.py [Test.zip] [--extracted ZipTest]
Exit code 1 on any mismatch.
"""
import io
import os
import struct
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ADF = os.path.join(HERE, '..', '..', '..', 'winuae', 'filemanager.adf')
d = open(ADF, 'rb').read()


def blk(n):
    return d[n * 512:(n + 1) * 512]


def lng(b, o):
    return struct.unpack('>l', b[o:o + 4])[0]


def children(n):
    b, out = blk(n), {}
    for i in range(72):
        h = lng(b, 24 + 4 * i)
        while h:
            hb = blk(h)
            out[hb[433:433 + hb[432]].decode('latin1').lower()] = h
            h = lng(hb, 496)
    return out


def lookup(path):
    n = 880
    for part in [p for p in path.split('/') if p]:
        n = children(n).get(part.lower())
        if n is None:
            return None
    return n


def content(n):
    e = blk(n)
    size, k, out = lng(e, 324), lng(e, 16), b''
    while k and len(out) < size:
        db = blk(k)
        out += db[24:24 + lng(db, 12)]
        k = lng(db, 16)
    return out[:size]


def amiga_prot(n):
    # AmigaDOS stores r/w/e/d as "denied"; the archive stores "allowed".
    return (lng(blk(n), 320) ^ 0x0F) & 0xFF


def main():
    args = sys.argv[1:]
    name = next((a for a in args if not a.startswith('--')), 'Test.zip')
    extracted = None
    if '--extracted' in args:
        extracted = args[args.index('--extracted') + 1]
    n = lookup(name)
    if n is None:
        print('BAD', name, 'not on the floppy')
        return 1
    z = zipfile.ZipFile(io.BytesIO(content(n)))
    bad = 0
    first = z.testzip()
    print('OK ' if first is None else 'BAD', 'zipfile.testzip()', first or '')
    bad += first is not None
    for zi in z.infolist():
        src = lookup(zi.filename)
        host, prot = zi.create_system, zi.external_attr >> 16
        line = '%-34s host=%d prot=%02x' % (zi.filename, host, prot)
        if src is None:
            print('BAD', line, 'no source')
            bad += 1
            continue
        ok = host == 1 and prot == amiga_prot(src)
        if not zi.is_dir():
            ok = ok and z.read(zi) == content(src)
            if extracted:
                out = lookup(extracted + '/' + zi.filename)
                ok = ok and out is not None and content(out) == z.read(zi) \
                    and amiga_prot(out) == prot
        print('OK ' if ok else 'BAD', line, '%d->%d' % (zi.file_size, zi.compress_size))
        bad += not ok
    print('%d entries, %d problems' % (len(z.infolist()), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
