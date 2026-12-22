"""Build the ZIP test data for the file manager's ZIP provider (task 6.x).

Writes into tools/tests/adfdata/ZipTest/, which make-adf.ps1 copies onto
both boot floppies (FILEMANAGER:ZipTest/). Run: python make-test-zips.py
Everything is deterministic (fixed dates), so the floppies only change when
this script does.
"""
import os
import random
import shutil
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'adfdata', 'ZipTest')
DATE = (2024, 5, 17, 13, 45, 0)


def entry(name, host, ext, method=zipfile.ZIP_STORED):
    zi = zipfile.ZipInfo(name, DATE)
    zi.create_system = host
    zi.external_attr = ext
    zi.compress_type = method
    return zi


def unix(mode, is_dir=False):
    return ((0o040000 if is_dir else 0o100000) | mode) << 16 | (0x10 if is_dir else 0)


def build():
    shutil.rmtree(OUT, ignore_errors=True)
    os.makedirs(OUT)

    # Unix host: explicit and implied directories, modes, a long name and
    # one deflated entry (refused until inflate lands in 6.2).
    with zipfile.ZipFile(os.path.join(OUT, 'mixed.zip'), 'w') as z:
        z.writestr(entry('readme.txt', 3, unix(0o644)), 'Read me: stored entry.\n')
        z.writestr(entry('tool', 3, unix(0o755)), 'pretend executable\n')
        z.writestr(entry('locked.txt', 3, unix(0o444)), 'read only\n')
        z.writestr(entry('docs/', 3, unix(0o755, True)), '')
        z.writestr(entry('docs/a.txt', 3, unix(0o644)), 'doc a\n')
        z.writestr(entry('docs/b.txt', 3, unix(0o644)), 'doc b\n' * 50)
        # No "src/" or "src/lib/" records: directories implied by paths.
        z.writestr(entry('src/main.c', 3, unix(0o644)), 'int main(void){return 0;}\n')
        z.writestr(entry('src/lib/x.c', 3, unix(0o644)), 'int x;\n')
        z.writestr(entry('src/lib/y.c', 3, unix(0o644)), 'int y;\n')
        z.writestr(entry('a_very_long_file_name_over_31_chars.txt', 3, unix(0o644)), 'long\n')
        z.writestr(entry('packed.txt', 3, unix(0o644), zipfile.ZIP_DEFLATED),
                   'deflate me ' * 400)

    # Amiga host (Info-ZIP convention): protection word in the high 16
    # bits, r/w/e/d stored as "allowed". Expected in the pane (hsparwed):
    #   script  -s--rwed   pure  --p-r-e-   hidden  h---rwed   arch ---arw-d
    with zipfile.ZipFile(os.path.join(OUT, 'amiga.zip'), 'w') as z:
        z.writestr(entry('script', 1, (0x40 | 0x0F) << 16), 'echo hi\n')
        z.writestr(entry('pure', 1, (0x20 | 0x08 | 0x02) << 16), 'x')
        z.writestr(entry('hidden', 1, (0x80 | 0x0F) << 16), 'x')
        z.writestr(entry('arch', 1, (0x10 | 0x08 | 0x04 | 0x01) << 16), 'x')

    # MS-DOS host attributes: 0x01 read-only, 0x02 hidden, 0x10 directory.
    #   plain ----rwed   readonly ----r-e-   hidden h---rwed
    with zipfile.ZipFile(os.path.join(OUT, 'dos.zip'), 'w') as z:
        z.writestr(entry('plain', 0, 0x20), 'x')
        z.writestr(entry('readonly', 0, 0x21), 'x')
        z.writestr(entry('hidden', 0, 0x22), 'x')
        z.writestr(entry('subdir/', 0, 0x10), '')
        z.writestr(entry('subdir/inner', 0, 0x20), 'x')

    # More entries than the KS1.3 pane cache (~170): streamed, unsorted.
    with zipfile.ZipFile(os.path.join(OUT, 'many.zip'), 'w') as z:
        for i in range(300):
            z.writestr(entry('f%03d.txt' % (299 - i), 3, unix(0o644)), str(i))

    # EOCD followed by a 2000-byte comment: found by the backwards scan.
    with zipfile.ZipFile(os.path.join(OUT, 'comment.zip'), 'w') as z:
        z.writestr(entry('one.txt', 3, unix(0o644)), 'one\n')
        z.writestr(entry('two.txt', 3, unix(0o644)), 'two\n')
        z.comment = b'C' * 2000

    # Central directory damaged: listing must report an error, not crash.
    data = bytearray(open(os.path.join(OUT, 'mixed.zip'), 'rb').read())
    cd = data.rfind(b'PK\x01\x02', 0, data.rfind(b'PK\x05\x06'))
    data[cd:cd + 4] = b'XXXX'
    open(os.path.join(OUT, 'corrupt.zip'), 'wb').write(bytes(data))

    # Not a ZIP at all.
    open(os.path.join(OUT, 'notzip.zip'), 'wb').write(b'just some text\n' * 20)

    # Deflate coverage (6.2). Originals also go to zip-expected/ (host only)
    # to compare extracted files byte for byte.
    rnd = random.Random(1234)
    words = ('amiga file manager window inflate deflate huffman stream '
             'floppy kickstart workbench drawer copy move archive').split()
    text = []
    while sum(len(w) + 1 for w in text) < 40000:
        text.append(rnd.choice(words))
    dynamic = ' '.join(text).encode()[:40000]          # dynamic blocks, >32K
    noise = bytes(rnd.randrange(256) for _ in range(20000))
    files = {
        'fixed.txt': b'hello hello hello hello\n',      # fixed Huffman
        'dynamic.txt': dynamic,
        'random.bin': bytes(rnd.randrange(256) for _ in range(3000)),  # stored
        'longdist.bin': noise + noise,                  # matches 20000 back
        'empty.txt': b'',
        'sub/nested.txt': dynamic[:2500],
    }
    exp = os.path.join(HERE, 'zip-expected', 'deflate')
    shutil.rmtree(os.path.join(HERE, 'zip-expected'), ignore_errors=True)
    with zipfile.ZipFile(os.path.join(OUT, 'deflate.zip'), 'w') as z:
        for name, data in files.items():
            z.writestr(entry(name, 3, unix(0o644), zipfile.ZIP_DEFLATED), data)
            os.makedirs(os.path.dirname(os.path.join(exp, name)), exist_ok=True)
            open(os.path.join(exp, name), 'wb').write(data)

    # Same text, wrong CRC in the central record: inflates fine, must fail
    # the CRC check (partial output removed).
    with zipfile.ZipFile(os.path.join(OUT, 'crcbad.zip'), 'w') as z:
        z.writestr(entry('dynamic.txt', 3, unix(0o644), zipfile.ZIP_DEFLATED), dynamic)
    data = bytearray(open(os.path.join(OUT, 'crcbad.zip'), 'rb').read())
    cd = data.rfind(b'PK\x01\x02')
    data[cd + 16] ^= 0xFF
    open(os.path.join(OUT, 'crcbad.zip'), 'wb').write(bytes(data))

    # Same text with compressed bytes damaged mid-stream.
    with zipfile.ZipFile(os.path.join(OUT, 'inflbad.zip'), 'w') as z:
        z.writestr(entry('dynamic.txt', 3, unix(0o644), zipfile.ZIP_DEFLATED), dynamic)
    data = bytearray(open(os.path.join(OUT, 'inflbad.zip'), 'rb').read())
    for k in range(400, 420):
        data[k] ^= 0x5A
    open(os.path.join(OUT, 'inflbad.zip'), 'wb').write(bytes(data))

    # A drawer named like an archive stays a drawer.
    os.makedirs(os.path.join(OUT, 'Folder.zip'))
    open(os.path.join(OUT, 'Folder.zip', 'inside.txt'), 'wb').write(b'plain file\n')


if __name__ == '__main__':
    build()
    for n in sorted(os.listdir(OUT)):
        p = os.path.join(OUT, n)
        print(n, 'DIR' if os.path.isdir(p) else os.path.getsize(p))
