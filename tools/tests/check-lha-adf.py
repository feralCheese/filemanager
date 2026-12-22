#!/usr/bin/env python3
"""After t-lha.ps1: check, on the live floppy image, what the Amiga did.

  1. FILEMANAGER:Out/Picasso96Install/... (copied out of LhaTest/deep.lha,
     five drawers deep) equals the PC extraction of the same archive;
  2. FILEMANAGER:Out/gpl-2 (out of LhaTest/lh7.lzh, -lh7-, 64K history on
     a 512K A500) equals the reference (delharc manifest);
  3. FILEMANAGER:New.lha, created on the Amiga with "Create LHA" from C and
     filemanager.exe, extracts byte-identically with delharc AND lhasa to
     the files on the floppy, and carries their protection bits.

Usage: python -I check-lha-adf.py [ADF]   (default winuae/filemanager.adf)
Exit code 1 on any mismatch.
"""
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ADF = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
    HERE, "..", "..", "..", "winuae", "filemanager.adf")
LHAHOST = os.path.join(HERE, "lha-host", "lhahost.exe")
LHASA = os.path.join(HERE, "lha-host", "lhasa", "lhasa_x.exe")
REPO = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
DELHARC = os.path.join(REPO, "src-research", "delharc", "target", "release",
                       "examples", "extract_all.exe")
GPL2 = "8177f97513213526df2cf6184d8ff986c675afb514d4e68a404010521b880643"

d = open(ADF, "rb").read()
bad = 0


def check(ok, what):
    global bad
    print(("ok   " if ok else "FAIL ") + what)
    bad += not ok


def blk(n):
    return d[n * 512:(n + 1) * 512]


def lng(b, o):
    return struct.unpack(">l", b[o:o + 4])[0]


def name(b):
    return b[433:433 + b[432]].decode("latin1")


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
    for part in path.split("/"):
        n = children(n).get(part.lower())
        if n is None:
            return None
    return n


def is_dir(n):
    return lng(blk(n), 508) == 2  # ST_USERDIR


def content(n):
    e = blk(n)
    size, k, out = lng(e, 324), lng(e, 16), b""
    while k and len(out) < size:  # OFS data blocks: 24-byte header
        db = blk(k)
        out += db[24:24 + lng(db, 12)]
        k = lng(db, 16)
    return out[:size]


def walk(n, prefix=""):
    """{relpath: bytes} of every file below directory block n."""
    out = {}
    for nm, h in children(n).items():
        if is_dir(h):
            out.update(walk(h, prefix + nm + "/"))
        else:
            out[prefix + nm] = content(h)
    return out


def tree(root):
    out = {}
    for dd, _ds, fs in os.walk(root):
        for f in fs:
            p = os.path.join(dd, f)
            out[os.path.relpath(p, root).replace(os.sep, "/").lower()] = \
                open(p, "rb").read()
    return out


tmp = tempfile.mkdtemp(prefix="lhaadf_")
try:
    # 1. deep.lha
    out = lookup("Out/Picasso96Install")
    check(out is not None and is_dir(out), "Out/Picasso96Install exists")
    if out:
        shutil.copy(os.path.join(HERE, "adfdata", "LhaTest", "deep.lha"),
                    os.path.join(tmp, "deep.lha"))
        os.makedirs(os.path.join(tmp, "ref"))
        subprocess.run([LHAHOST, "extract", "deep.lha", "ref"], cwd=tmp,
                       capture_output=True)
        ref = {k[len("picasso96install/"):]: v
               for k, v in tree(os.path.join(tmp, "ref")).items()
               if k.startswith("picasso96install/")}
        got = walk(out)
        check(got == ref and len(ref) >= 2,
              "deep.lha drawer copied out byte-exact (%d files, 5 levels)"
              % len(ref))
    # 2. lh7
    n = lookup("Out/gpl-2")
    check(n is not None and hashlib.sha256(content(n)).hexdigest() == GPL2,
          "Out/gpl-2 from lh7.lzh matches the reference")
    # 3. New.lha
    n = lookup("New.lha")
    check(n is not None, "New.lha exists")
    if n:
        arch = os.path.join(tmp, "New.lha")
        open(arch, "wb").write(content(n))
        want = {"c/" + k: v for k, v in walk(lookup("C")).items()}
        want["filemanager.exe"] = content(lookup("filemanager.exe"))
        for tool, exe in (("delharc", DELHARC), ("lhasa", LHASA)):
            od = os.path.join(tmp, tool)
            os.makedirs(od)
            r = subprocess.run([exe, arch, od], capture_output=True,
                               text=True)
            got = tree(od)
            check(r.returncode == 0 and got == want,
                  "New.lha extracts byte-exact with %s (%d files)"
                  % (tool, len(want)))
        # Protection bytes: level-1 headers, attribute byte at 19.
        data, off, prot_ok, seen = open(arch, "rb").read(), 0, True, 0
        while off < len(data) and data[off]:
            hs, nl = data[off], data[off + 21]
            nm = data[off + 22:off + 22 + nl].decode("latin1").lower()
            skip = struct.unpack("<I", data[off + 7:off + 11])[0]
            if data[off + 2:off + 7] != b"-lhd-" and nl:
                src = lookup(("C/" + nm) if nm in ("cls", "add21k") else nm)
                adf_prot = lng(blk(src), 320) & 0xFF if src else -1
                prot_ok &= data[off + 19] == adf_prot
                seen += 1
            off += hs + 2 + skip
        check(prot_ok and seen == len(want),
              "New.lha carries each file's protection byte (%d)" % seen)
        print("info New.lha %d bytes from %d" %
              (len(data), sum(len(v) for v in want.values())))
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("PASS" if not bad else "FAIL (%d)" % bad)
sys.exit(1 if bad else 0)
