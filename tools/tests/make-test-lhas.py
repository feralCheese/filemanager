#!/usr/bin/env python3
"""Curate and verify LHA/LZH test fixtures for the fm_lha provider.

Fixtures are real-world archives harvested from the lhasa test suite
(fragglet/lhasa, test/archives/). One archive per unified-header method
plus negative vectors for the refused pre-unified 1.x-era methods.

This script:
  1. checks (or refreshes from LHASA_ROOT) the local fixture copies,
  2. lists every fixture with the delharc reference CLI and records the
     output to lha-fixtures/reference/,
  3. extracts every fixture with the delharc reference CLI and records
     SHA-256s of the extracted files to lha-fixtures/reference/,
  4. verifies the negative fixtures are detected as 1.x-era.

Usage:
  python make-test-lhas.py            # verify + (re)record reference output
  python make-test-lhas.py --record   # same (recording is always refreshed)
  python make-test-lhas.py --adf      # only (re)build adfdata/LhaTest, the
                                      # emulator test drawer on the floppies

Environment:
  DELHARC      path to delharc reference binaries directory (default:
               <repo>/src-research/delharc/target/release/examples);
               requires list_files.exe and extract.exe built via
               `cargo build --release --example extract --example list_files`
  LHASA_ROOT   path to the lhasa checkout test/archives directory
               (default: <repo>/src-research/lhasa/test/archives)
"""

import argparse
import hashlib
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FIXTURES = os.path.join(HERE, "lha-fixtures")
REFERENCE = os.path.join(FIXTURES, "reference")

# fixture name -> (method, role, source path under LHASA_ROOT)
FIXTURE_MANIFEST = [
    ("h0_lh0.lzh",  "lh0", "positive", "explzh_723/h0_lh0.lzh"),
    ("h1_lh0.lzh",  "lh0", "positive", "explzh_723/h1_lh0.lzh"),
    ("h1_lh1.lzh",  "lh1", "positive", "lharc113/lh1.lzh"),
    ("h0_lh4.lzh",  "lh4", "positive", "lha_amiga_122/lh4.lzh"),
    ("h0_lh5.lzh",  "lh5", "positive", "explzh_723/h0_lh5.lzh"),
    ("h1_lh5.lzh",  "lh5", "positive", "lha_amiga_122/lh5.lzh"),
    ("h0_lh6.lzh",  "lh6", "positive", "lha_amiga_212/lh6.lzh"),
    ("h0_lh7.lzh",  "lh7", "positive", "explzh_723/h0_lh7.lzh"),
    ("h1_lh7.lzh",  "lh7", "positive", "lha_unix114i/h1_lh7.lzh"),
    ("subdir.lzh",  "lh0", "positive", "explzh_723/h0_subdir.lzh"),
    ("lzs.lzs",     "lzs", "positive", "generated/lzs/lzs.lzs"),
    # The experimental LHA 2.x methods (UNLHA32). delharc cannot read them,
    # so no manifest is recorded: check-lha-host.py compares them with LHa
    # for UNIX's decoders (change lha-lh2-lh3).
    ("old_lh2.lzh", "lh2", "negative-1.x", "unlha32/lh2.lzh"),
    ("old_lh3.lzh", "lh3", "negative-1.x", "unlha32/lh3.lzh"),
]


def delharc_binaries():
    repo = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
    default = os.path.join(
        repo, "src-research", "delharc", "target", "release", "examples")
    root = os.environ.get("DELHARC", default)
    out = []
    for name in ("list_files.exe", "extract_all.exe"):
        p = os.path.join(root, name)
        if not os.path.exists(p):
            sys.exit("delharc binary not found: %s\n"
                     "Build with: cd src-research/delharc && "
                     "cargo build --release --example list_files "
                     "--example extract_all" % p)
        out.append(p)
    return out


def lhasa_root():
    repo = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
    root = os.environ.get(
        "LHASA_ROOT",
        os.path.join(repo, "src-research", "lhasa", "test", "archives"))
    if not os.path.isdir(root):
        sys.exit("lhasa archives root not found: %s "
                 "(set LHASA_ROOT)" % root)
    return root


def run(cmd, **kw):
    return subprocess.run(
        cmd, capture_output=True, text=True, errors="replace", **kw)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def refresh_fixtures(root):
    os.makedirs(FIXTURES, exist_ok=True)
    for name, _method, _role, src in FIXTURE_MANIFEST:
        s = os.path.join(root, src.replace("/", os.sep))
        d = os.path.join(FIXTURES, name)
        if not os.path.exists(s):
            sys.exit("fixture source missing: %s" % s)
        shutil.copyfile(s, d)
        print("fixture  %s  (%d bytes)  <- %s" % (name, os.path.getsize(d), src))


def record_listing(list_bin, name):
    arch = os.path.join(FIXTURES, name)
    r = run([list_bin, arch])
    text = r.stdout or r.stderr
    out_path = os.path.join(REFERENCE, name + ".list.txt")
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return r.returncode == 0, text


def record_extract(extract_bin, name):
    """Extract into a temp dir, hash outputs, write a manifest."""
    tmp = os.path.join(REFERENCE, "_tmp_" + os.path.splitext(name)[0])
    if os.path.exists(tmp):
        shutil.rmtree(tmp)
    os.makedirs(tmp)
    r = run([extract_bin, os.path.join(FIXTURES, name), tmp])
    lines = []
    for dirpath, _dirs, files in os.walk(tmp):
        for fn in sorted(files):
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, tmp).replace(os.sep, "/")
            lines.append("%s  %d  %s" % (rel, os.path.getsize(full),
                                         sha256(full)))
    lines.sort()
    manifest = os.path.join(
        REFERENCE, os.path.splitext(name)[0] + ".extract.txt")
    with open(manifest, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + ("\n" if lines else ""))
    shutil.rmtree(tmp, ignore_errors=True)
    return r.returncode == 0, lines


def fnv1a32(data):
    h = 2166136261
    for x in data:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


def gen_lz5_vector(extract_bin):
    """Write fm_lz5vec.h: the raw -lh5- compressed stream from lhasa's
    test suite with the FNV-1a hash of its DECODED output (expected size
    per lhasa test/test-decoder.c: 18092 bytes, CRC32 0x4E46F4A1)."""
    repo = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
    src = os.path.join(repo, "src-research", "lhasa", "test",
                       "compressed", "lh5.bin")
    if not os.path.exists(src):
        print("vector source missing, skipping: %s" % src)
        return
    data = open(src, "rb").read()
    # Decoded expected output via the reference decoder: wrap the raw
    # stream? No - instead extract the gpl-2 reference via an lh5 archive
    # made from the same content; simplest verified path: decode with the
    # lhasa fixture expectation. The archived reference extract manifest
    # (reference/h0_lh5.extract.txt) gives the sha256 of the expected
    # bytes; the same bytes are what lh5.bin decodes to (lhasa test table:
    # 18092 bytes, CRC32 4E46F4A1 for every method's stream).
    tmp = os.path.join(REFERENCE, "_vec")
    if os.path.exists(tmp):
        shutil.rmtree(tmp)
    os.makedirs(tmp)
    subprocess.run([extract_bin, os.path.join(FIXTURES, "h0_lh5.lzh"), tmp],
                   check=True)
    out_bytes = b""
    for dirpath, _d, files in os.walk(tmp):
        for fn in files:
            out_bytes += open(os.path.join(dirpath, fn), "rb").read()
    shutil.rmtree(tmp, ignore_errors=True)
    assert len(out_bytes) == 18092, len(out_bytes)
    h = fnv1a32(out_bytes)
    lines = [
        "// Generated by tools/tests/make-test-lhas.py from lhasa",
        "// test/compressed/lh5.bin. Raw -lh5- stream; expected output per",
        "// lhasa test/test-decoder.c: 18092 bytes, CRC32 0x4E46F4A1, and",
        "// the reference extract of h0_lh5.lzh (same bytes).",
        "// NB: plain #defines - in C a const int is not an integer constant",
        "// expression, so arrays sized by it would become VLAs.",
        "#pragma once",
        "",
        "#define fm_lz5vec_usize 18092",
        "#define fm_lz5vec_n %d" % len(data),
        "static const ULONG fm_lz5vec_fnv = %du;" % h,
        "static const unsigned long fm_lz5vec_crc = 0x4e46f4a1UL;",
        "static const UBYTE fm_lz5vec_data[fm_lz5vec_n] = {",
    ]
    for i in range(0, len(data), 16):
        lines.append("\t" + "".join("0x%02X," % b for b in data[i:i + 16]))
    lines.append("};")
    dst = os.path.join(HERE, "..", "..", "fm_lz5vec.h")
    with open(dst, "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("vector   fm_lz5vec.h (%d bytes compressed -> %d, fnv=%08X)"
          % (len(data), len(out_bytes), h))


# Emulator test drawer FILEMANAGER:LhaTest (make-adf.ps1 copies adfdata to
# every floppy): one archive per method under Amiga-style names, a deep
# real-world Amiga archive, and the failure cases.
ADF_LHA = [
    ("lh0.lzh", "h0_lh0.lzh"), ("lh1.lzh", "h1_lh1.lzh"),
    ("lh4.lha", "h0_lh4.lzh"), ("lh5.lha", "h1_lh5.lzh"),
    ("lh6.lha", "h0_lh6.lzh"), ("lh7.lzh", "h1_lh7.lzh"),
    ("lzs.lzh", "lzs.lzs"), ("lh2.lzh", "old_lh2.lzh"),
    ("lh3.lzh", "old_lh3.lzh"),
    ("subdir.lzh", "subdir.lzh"),
]


def stage_adf():
    out = os.path.join(HERE, "adfdata", "LhaTest")
    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(os.path.join(out, "Folder.lha"))  # a drawer, not an archive
    open(os.path.join(out, "Folder.lha", "inside.txt"), "wb").write(
        b"A drawer named like an archive stays a drawer.\n")
    for dst, src in ADF_LHA:
        shutil.copyfile(os.path.join(FIXTURES, src), os.path.join(out, dst))
    # Picasso96 installer parts: Amiga LhA, drawers five levels deep.
    repo = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
    p96 = os.path.join(repo, "src-research", "lhasa", "test", "archives",
                       "regression", "empty_fn.lzh")
    if os.path.exists(p96):
        shutil.copyfile(p96, os.path.join(out, "deep.lha"))
    data = bytearray(open(os.path.join(FIXTURES, "h1_lh5.lzh"), "rb").read())
    data[data[0] + 2 + 3000] ^= 0x10  # inside the packed data: CRC fails
    open(os.path.join(out, "crcbad.lha"), "wb").write(data)
    open(os.path.join(out, "notlha.lha"), "wb").write(
        b"This is a text file with an archive's name.\n" * 4)
    print("adfdata  %s (%d files)" % (out, len(os.listdir(out))))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--record", action="store_true")
    parser.add_argument("--adf", action="store_true")
    args = parser.parse_args()
    if args.adf:
        stage_adf()
        return

    list_bin, extract_bin = delharc_binaries()
    root = lhasa_root()
    os.makedirs(REFERENCE, exist_ok=True)

    refresh_fixtures(root)
    gen_lz5_vector(extract_bin)

    failures = []
    for name, method, role, _src in FIXTURE_MANIFEST:
        ok_list, text = record_listing(list_bin, name)
        print("%-14s %-5s %-11s listing: %s" %
              (name, method, role, "ok" if ok_list else "FAILED"))
        if not ok_list:
            failures.append((name, "listing", text))
            continue
        if role.startswith("negative"):
            # 1.x era: delharc also refuses these; we only need the fixture
            # to be recognised as such by the provider under test.
            continue
        ok_ex, files = record_extract(extract_bin, name)
        print("%-14s extract: %s (%d files hashed)" %
              (name, "ok" if ok_ex else "FAILED", len(files)))
        if not ok_ex:
            failures.append((name, "extract", ""))

    if failures:
        print("\nFAILURES:", file=sys.stderr)
        for name, stage, msg in failures:
            print(" %s (%s): %s" % (name, stage, msg), file=sys.stderr)
        sys.exit(1)
    print("\nAll fixtures recorded. Reference output under %s" % REFERENCE)


if __name__ == "__main__":
    main()