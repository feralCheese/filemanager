#!/usr/bin/env python3
"""Differential checks of the LHA provider on the PC (tools/tests/lha-host).

Runs the real fm_lha.c (+ fm_lz5/fm_lh1/fm_lzs/fm_lh5w) built for the host by
lha-host/build.sh against:
  1. every fixture in lha-fixtures/: listing must work; extraction must match
     the delharc reference manifests (reference/*.extract.txt) byte for byte,
     with read sizes 4096 (fm_ops' copy buffer), 1 and 777 (matches that
     straddle reads); -lh2-/-lh3- entries must refuse with NOTSUP;
  2. damaged copies: a flipped data byte must fail the CRC (BADARCHIVE), a
     flipped header byte must fail the listing;
  3. packing: archives created by fm_lha (-lh5-) from a test tree must
     extract byte-identically with fm_lha itself AND with the delharc
     reference extractor; a cancelled (cut-off) entry must leave a valid
     archive without it.

Usage: python check-lha-host.py   (builds lhahost.exe first)
"""
import hashlib
import os
import random
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HOST = os.path.join(HERE, "lha-host")
EXE = os.path.join(HOST, "lhahost.exe")
FIX = os.path.join(HERE, "lha-fixtures")
REF = os.path.join(FIX, "reference")
REPO = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
DELHARC = os.path.join(REPO, "src-research", "delharc", "target", "release",
                       "examples", "extract_all.exe")
LHASA = os.path.join(HOST, "lhasa", "lhasa_x.exe")
# -lh2-/-lh3- reference built from LHa for UNIX's own decoders (lhaunix/).
LHAUNIX = os.path.join(HOST, "lhaunix", "lhaunix_ref.exe")
CORPUS = os.path.join(REPO, "src-research", "lhasa", "test", "archives")

fails = []


def check(ok, what):
    print(("  ok   " if ok else "  FAIL ") + what)
    if not ok:
        fails.append(what)


def run(args, cwd):
    r = subprocess.run([EXE] + args, cwd=cwd, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def tree_hashes(root):
    out = {}
    for d, _dirs, files in os.walk(root):
        for f in files:
            p = os.path.join(d, f)
            out[os.path.relpath(p, root).replace(os.sep, "/").lower()] = (
                os.path.getsize(p), sha(p))
    return out


def manifest(name):
    m = {}
    p = os.path.join(REF, os.path.splitext(name)[0] + ".extract.txt")
    if not os.path.exists(p):
        return None
    for line in open(p):
        parts = line.split()
        if len(parts) == 3:
            m[parts[0].lower()] = (int(parts[1]), parts[2])
    return m


def fixtures(tmp):
    print("fixtures:")
    work = os.path.join(tmp, "fx")
    os.makedirs(work)
    for name in sorted(os.listdir(FIX)):
        src = os.path.join(FIX, name)
        if not os.path.isfile(src):
            continue
        arch = os.path.splitext(name)[0] + ".lzh"  # .lzs is not claimed
        shutil.copy(src, os.path.join(work, arch))
        rc, out = run(["list", arch], work)
        check(rc == 0, "%s lists (%d lines)" % (name, out.count("\n")))
        ref = manifest(name)
        for chunk in ("4096", "1", "777"):
            od = os.path.join(work, "out_%s_%s" % (name, chunk))
            os.makedirs(od)
            rc, out = run(["extract", arch, od, chunk], work)
            if name.startswith("old_lh"):
                # No delharc manifest (it cannot read them): LHa for
                # UNIX's decoders are the reference, and the header CRC-16
                # is checked by the provider itself.
                rp = os.path.join(work, "ref_" + name)
                subprocess.run([LHAUNIX, "dec", os.path.join(work, arch), rp],
                               capture_output=True)
                got = tree_hashes(od)
                want = {"license.mit": (os.path.getsize(rp), sha(rp))} \
                    if os.path.exists(rp) else None
                check(rc == 0 and got == want,
                      "%s extracts like LHa for UNIX, reads of %s"
                      % (name, chunk))
                continue
            got = tree_hashes(od)
            check(rc == 0 and ref is not None and got == ref,
                  "%s extracts byte-exact, reads of %s" % (name, chunk))
            if got != ref:
                print("    got", got, "\n    want", ref, "\n", out)


def lh23(tmp):
    """-lh2-/-lh3- beyond the two small real archives: streams made from
    large inputs with lhaunix_ref (LHa's dhuf.c tree for -lh2-, shuf.c's
    block format for -lh3-) reach the adaptive trees' rebuilds (32K codes /
    32K matches), all 128 offset bands, multi-block streams and every
    offset-table form. Each must decode to the input with LHa for UNIX's
    decoders AND with fm_lha; then random damage must fail cleanly."""
    import random
    print("lh2/lh3 (against LHa for UNIX's decoders):")
    if not os.path.exists(LHAUNIX):
        check(False, "lhaunix_ref missing (src-research/lha-unix)")
        return
    work = os.path.join(tmp, "l23")
    os.makedirs(work)
    r = random.Random(7)
    words = ["".join(r.choice("abcdefghijklmnopqrstuvwxyz")
                     for _ in range(r.randint(2, 9))) for _ in range(3000)]
    exe = os.path.join(HERE, "..", "..", "out", "filemanager.exe")
    inputs = {
        "text": " ".join(r.choice(words) for _ in range(90000)).encode(),
        "random": bytes(r.getrandbits(8) for _ in range(60000)),
        "zeros": bytes(150000),
        "code": open(exe, "rb").read() if os.path.exists(exe)
        else open(__file__, "rb").read() * 20,
    }
    for name, data in inputs.items():
        src = os.path.join(work, name + ".bin")
        open(src, "wb").write(data)
        for m, seed in (("enc2", "0"), ("enc3", "1"), ("enc3", "77")):
            arch = os.path.join(work, "a.lzh")
            e = subprocess.run([LHAUNIX, m, src, arch, seed],
                               capture_output=True, text=True)
            rp = os.path.join(work, "ref.out")
            subprocess.run([LHAUNIX, "dec", arch, rp], capture_output=True)
            ok_ref = os.path.exists(rp) and open(rp, "rb").read() == data
            od = os.path.join(work, "own")
            shutil.rmtree(od, ignore_errors=True)
            os.makedirs(od)
            rc, out = run(["extract", "a.lzh", od, "777"], work)
            got = os.path.join(od, "data.bin")
            ok_own = rc == 0 and open(got, "rb").read() == data
            info = e.stderr.strip().splitlines()[-1] if e.stderr else ""
            check(e.returncode == 0 and ok_ref and ok_own,
                  "%s %s: LHa decodes %s, fm_lha %s (%s)"
                  % (name, "-lh2-" if m == "enc2" else "-lh3- seed " + seed,
                     "ok" if ok_ref else "WRONG", "ok" if ok_own else "WRONG",
                     info))
    # Damage: flip random bytes of the packed data; every result must be
    # the original or a clean error - never a crash, hang or other bytes.
    fr = random.Random(3)
    for m in ("enc2", "enc3"):
        src = os.path.join(work, "text.bin")
        data = open(src, "rb").read()[:40000]
        open(src, "wb").write(data)
        good = os.path.join(work, "good.lzh")
        subprocess.run([LHAUNIX, m, src, good, "5"], capture_output=True)
        base = open(good, "rb").read()
        hs = base[0] + 2
        bad = errors = 0
        for i in range(60):
            d = bytearray(base)
            d[hs + fr.randrange(len(base) - hs - 1)] ^= 1 << fr.randrange(8)
            open(os.path.join(work, "f.lzh"), "wb").write(d)
            od = os.path.join(work, "fz")
            shutil.rmtree(od, ignore_errors=True)
            os.makedirs(od)
            try:
                p = subprocess.run([EXE, "extract", "f.lzh", od], cwd=work,
                                   capture_output=True, text=True, timeout=30)
            except subprocess.TimeoutExpired:
                bad += 1
                continue
            got = os.path.join(od, "data.bin")
            if p.returncode == 0:
                bad += open(got, "rb").read() != data
            elif p.returncode == 1 and "BADARCHIVE" in p.stdout:
                errors += 1
            else:
                bad += 1  # crashed
        check(bad == 0, "%s: 60 damaged copies -> %d reported damaged, "
              "rest intact, no crash or hang"
              % ("-lh2-" if m == "enc2" else "-lh3-", errors))


def damaged(tmp):
    print("damage:")
    work = os.path.join(tmp, "dm")
    os.makedirs(work)
    data = bytearray(open(os.path.join(FIX, "h0_lh5.lzh"), "rb").read())
    hs = data[0] + 2
    d1 = bytearray(data)
    d1[hs + 3000] ^= 0x10
    open(os.path.join(work, "data.lzh"), "wb").write(d1)
    rc, out = run(["test", "data.lzh"], work)
    check(rc != 0 and "BADARCHIVE" in out, "flipped data byte -> BADARCHIVE")
    for nm, ch in (("lh1", "h1_lh1.lzh"), ("lh7", "h1_lh7.lzh"),
                   ("lh0", "h0_lh0.lzh")):
        d = bytearray(open(os.path.join(FIX, ch), "rb").read())
        d[len(d) // 2] ^= 0x01
        open(os.path.join(work, nm + ".lzh"), "wb").write(d)
        rc, out = run(["test", nm + ".lzh"], work)
        check(rc != 0 and "BADARCHIVE" in out,
              "flipped byte in %s data -> BADARCHIVE" % nm)
    d2 = bytearray(data)
    d2[9] ^= 0x01  # packed size, covered by the header checksum
    open(os.path.join(work, "hdr.lzh"), "wb").write(d2)
    rc, out = run(["list", "hdr.lzh"], work)
    check(rc != 0 and "BADARCHIVE" in out, "flipped header byte -> BADARCHIVE")
    open(os.path.join(work, "trunc.lzh"), "wb").write(data[:len(data) // 2])
    rc, out = run(["test", "trunc.lzh"], work)
    check(rc != 0, "truncated archive fails")
    open(os.path.join(work, "not.lzh"), "wb").write(b"hello, not an lha" * 9)
    rc, out = run(["list", "not.lzh"], work)
    check(rc != 0 and "BADARCHIVE" in out, "non-LHA file -> BADARCHIVE")


def make_tree(root):
    rnd = random.Random(1234)
    os.makedirs(os.path.join(root, "src", "sub", "deeper"))
    os.makedirs(os.path.join(root, "src", "emptydir"))
    gpl = os.path.join(REF, "..", "h0_lh0.lzh")  # some real binary data
    files = {
        "src/empty.txt": b"",
        "src/one.txt": b"x",
        "src/text.txt": open(os.path.join(HERE, "check-lha-host.py"),
                             "rb").read() * 3,
        "src/zeros.bin": bytes(70000),
        "src/random.bin": bytes(rnd.getrandbits(8) for _ in range(20000)),
        "src/sub/runs.bin": b"".join(bytes([i % 7]) * (i % 300)
                                     for i in range(600)),
        "src/sub/deeper/real.bin": open(gpl, "rb").read(),
        "src/sub/deeper/long.txt": (b"The quick brown fox " * 5000),
    }
    for rel, data in files.items():
        open(os.path.join(root, rel), "wb").write(data)
    return files


def packing(tmp):
    print("packing:")
    work = os.path.join(tmp, "pk")
    os.makedirs(work)
    files = make_tree(work)
    rc, out = run(["pack", "new.lha", "src"], work)
    check(rc == 0, "pack a tree into new.lha")
    if rc:
        print(out)
        return
    want = {k.lower(): (len(v), hashlib.sha256(v).hexdigest())
            for k, v in files.items()}
    rc, lst = run(["list", "new.lha"], work)
    check(rc == 0 and "src/emptydir/" in lst, "own listing shows drawers")
    od = os.path.join(work, "own")
    os.makedirs(od)
    rc, out = run(["extract", "new.lha", od], work)
    check(rc == 0 and tree_hashes(od) == want, "own extract byte-exact")
    # Protection bits: every packed file's printed bits in the listing.
    packed = dict(l.split()[1:3] for l in
                  run(["pack", "new2.lha", "src"], work)[1].splitlines()
                  if l.startswith("packed"))
    listed = {}
    for l in run(["list", "new2.lha"], work)[1].splitlines():
        p = l.split()
        if len(p) >= 4 and not p[0].endswith("/"):
            listed[p[0]] = p[3]
    check(packed and all(listed.get(k) == v for k, v in packed.items()),
          "protection bits round-trip (%d files)" % len(packed))
    if os.path.exists(DELHARC):
        rd = os.path.join(work, "ref")
        os.makedirs(rd)
        r = subprocess.run([DELHARC, os.path.join(work, "new.lha"), rd],
                           capture_output=True, text=True)
        got = tree_hashes(rd)
        check(r.returncode == 0 and got == want,
              "delharc (reference) extracts fm_lha's archive byte-exact")
        if got != want:
            print(r.stdout, r.stderr, got.keys())
        check(os.path.isdir(os.path.join(rd, "src", "emptydir")),
              "delharc recreates the empty drawer")
    else:
        check(False, "delharc missing: %s" % DELHARC)
    if os.path.exists(LHASA):
        rd = os.path.join(work, "lhasa")
        os.makedirs(rd)
        r = subprocess.run([LHASA, os.path.join(work, "new.lha"), rd],
                           capture_output=True, text=True)
        check(r.returncode == 0 and tree_hashes(rd) == want,
              "lhasa (reference) extracts fm_lha's archive byte-exact")
    rc, out = run(["packcut", "cut.lha", "src"], work)
    rc2, lst = run(["list", "cut.lha"], work)
    check(rc == 0 and rc2 == 0 and ".txt" not in lst and ".bin" not in lst
          and "src/sub/" in lst,
          "cut-off entries vanish, the archive stays valid")
    if os.path.exists(DELHARC):
        rd = os.path.join(work, "refcut")
        os.makedirs(rd)
        r = subprocess.run([DELHARC, os.path.join(work, "cut.lha"), rd],
                           capture_output=True, text=True)
        check(r.returncode == 0 and tree_hashes(rd) == {},
              "delharc reads the cut archive (drawers only)")
    rc, out = run(["pack", "new.lha", "src"], work)
    check(rc != 0 and "NOTSUP" in out, "an existing archive is not modified")
    sz = os.path.getsize(os.path.join(work, "new.lha"))
    total = sum(len(v) for v in files.values())
    print("  info packed %d bytes into %d (%.0f%%)" % (total, sz,
                                                       100.0 * sz / total))


# Corpus archives where fm_lha deliberately differs from lhasa.
KNOWN = {
    "unlha32/": "-lh2-/-lh3-: lhasa and delharc cannot read them; LHa for "
                "UNIX is their reference (fixtures and lh2/lh3 sections)",
    "maclha_224/": "MacLHA entries keep their MacBinary wrapper "
                   "(lhasa unwraps them; no meaning on an Amiga)",
    "symlink": "Unix symbolic links are skipped (not representable)",
    "abspath.lzh": "absolute paths stay inside the destination "
                   "(lhasa writes to the absolute path)",
    "empty_fn.lzh": "two entries with the same name: fm_lha extracts the "
                    "first for both (lhasa: the last one wins)",
}


def corpus(tmp):
    """Every archive of lhasa's test corpus: where lhasa extracts it, fm_lha
    must produce the same files; where fm_lha refuses, it must be a method
    it does not claim (NOTSUP), never wrong data."""
    print("corpus (lhasa test/archives, compared with lhasa):")
    if not (os.path.isdir(CORPUS) and os.path.exists(LHASA)):
        check(False, "corpus or lhasa_x missing")
        return
    work = os.path.join(tmp, "cp")
    os.makedirs(work)
    n = same = refused = 0
    for d, _dirs, files in os.walk(CORPUS):
        for f in sorted(files):
            if not f.lower().endswith((".lzh", ".lha", ".lzs", ".pma")):
                continue
            n += 1
            tag = "%s/%s" % (os.path.basename(d), f)
            case = os.path.join(work, "c%d" % n)
            os.makedirs(os.path.join(case, "ref"))
            os.makedirs(os.path.join(case, "own"))
            shutil.copy(os.path.join(d, f), os.path.join(case, "a.lzh"))
            r = subprocess.run([LHASA, os.path.join(case, "a.lzh"),
                                os.path.join(case, "ref")],
                               capture_output=True, text=True)
            rc, out = run(["extract", "a.lzh", "own"], case)
            ref = tree_hashes(os.path.join(case, "ref"))
            own = tree_hashes(os.path.join(case, "own"))
            if rc == 0 and own == ref:
                same += 1
                continue
            if rc == 0 and os.path.exists(DELHARC):
                dd = os.path.join(case, "delharc")
                os.makedirs(dd)
                subprocess.run([DELHARC, os.path.join(case, "a.lzh"), dd],
                               capture_output=True)
                if tree_hashes(dd) == own and own:
                    same += 1
                    print("  note %s: lhasa reads it differently, delharc "
                          "agrees with fm_lha" % tag)
                    continue
            why = [v for k, v in KNOWN.items() if k in tag]
            if why:
                refused += 1
                print("  note %s: expected - %s" % (tag, why[0]))
                continue
            # Allowed: entries fm_lha refuses (NOTSUP); everything it did
            # extract must equal lhasa's output.
            partial = all(ref.get(k) == v for k, v in own.items())
            only_notsup = all(("NOTSUP" in l) for l in out.splitlines()
                              if "FAIL" in l and "FAILURES" not in l)
            if partial and only_notsup and "FAIL" in out:
                refused += 1
                print("  note %s: %s" % (tag, " ".join(
                    l.strip() for l in out.splitlines() if "FAIL" in l
                    and "FAILURES" not in l)[:150]))
                continue
            if r.returncode != 0 and rc != 0:
                refused += 1
                print("  note %s: both refuse (lhasa rc %d)" % (tag,
                                                              r.returncode))
                continue
            check(False, "%s differs from lhasa: %s" % (tag, out[-300:]))
    check(same > 0, "%d of %d corpus archives identical to lhasa, %d with "
          "refused entries only" % (same, n, refused))


def main():
    r = subprocess.run(["sh", os.path.join(HOST, "build.sh")],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stdout, r.stderr)
        sys.exit("build failed")
    tmp = tempfile.mkdtemp(prefix="lhahost_")
    try:
        fixtures(tmp)
        damaged(tmp)
        packing(tmp)
        lh23(tmp)
        corpus(tmp)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("\n%s (%d failed)" % ("FAIL" if fails else "PASS", len(fails)))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
