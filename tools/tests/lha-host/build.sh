#!/bin/sh
# Build the host LHA harness: the real fm_lha.c, codecs, CRC and provider
# registry, compiled for the PC against stubs (tools/tests/lha-host/stub)
# with a host-file provider (host.c). Sources are copied first so that
# #include "support/..." resolves to the stubs, not the Amiga headers.
# Usage: sh build.sh  -> lhahost.exe next to this script.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
FM=$(cd "$HERE/../../.." && pwd)
B="$HERE/build"
rm -rf "$B"; mkdir -p "$B"
cp -r "$HERE/stub/." "$B/"
for f in fm_lha.c fm_lha.h fm_lz5.c fm_lz5.h fm_lh1.c fm_lh1.h fm_lh2.c fm_lh2.h fm_lzs.c fm_lzs.h \
         fm_lh5w.c fm_lh5w.h fm_crc.c fm_crc.h fm_provider.c fm_provider.h \
         fm_sys.h fm_str.h; do cp "$FM/$f" "$B/"; done
cp "$HERE/host.c" "$B/"
cd "$B"
python -m ziglang cc -O1 -g -Wall -Wno-unused-function -I. -o "$HERE/lhahost.exe" \
  host.c fm_lha.c fm_lz5.c fm_lh1.c fm_lh2.c fm_lzs.c fm_lh5w.c fm_crc.c fm_provider.c
echo built "$HERE/lhahost.exe"
# -lh2-/-lh3- reference: LHa for UNIX's dhuf.c/shuf.c/maketbl.c/maketree.c
# (jca02266/lha, cloned into src-research/lha-unix) with lhaunix/ref.c.
U="$FM/../../src-research/lha-unix/src"
if [ -d "$U" ]; then
  R="$HERE/build/lhaunix"
  mkdir -p "$R"
  cp "$U/dhuf.c" "$U/shuf.c" "$U/maketbl.c" "$U/maketree.c" "$HERE/lhaunix/lha.h" "$HERE/lhaunix/ref.c" "$R/"
  python -m ziglang cc -O1 -w -I"$R" -o "$HERE/lhaunix/lhaunix_ref.exe" \
    "$R/ref.c" "$R/shuf.c" "$R/maketbl.c" "$R/maketree.c"
  echo built "$HERE/lhaunix/lhaunix_ref.exe"
fi
# Second reference implementation: lhasa (fragglet/lhasa) as a library.
L="$FM/../../src-research/lhasa/lib"
if [ -d "$L" ] && [ ! -f "$HERE/lhasa/lhasa_x.exe" ]; then
  python -m ziglang cc -O1 -w -I"$L" -I"$L/public" -o "$HERE/lhasa/lhasa_x.exe" \
    "$HERE/lhasa/lhasa_x.c" $(ls "$L"/*.c | grep -v -e lha_arch_unix \
      -e bit_stream_reader -e tree_decode -e pma_common -e lh_new_decoder)
  echo built "$HERE/lhasa/lhasa_x.exe"
fi
