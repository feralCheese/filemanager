# Task 6.1 verification on KS1.3 (A500-512K.uae), stock speed, hands-off:
# ZIP archives browse as directory-like locations. Needs the floppy built
# by make-adf.ps1 with tools\tests\adfdata\ZipTest (make-test-zips.py).
# Restarts WinUAE. Typing starts ~60 s after launch and runs ~15 minutes.
# Screenshots: $env:FM_SHOTS (default %TEMP%\fm-shots), t61_*.png.
#
# Tree under FILEMANAGER:ZipTest (sorted): amiga.zip comment.zip
# corrupt.zip dos.zip Folder.zip many.zip mixed.zip notzip.zip.
# Expected:
#   amiga    arch ---arw-d, hidden h---rwed, pure --p-r-e-, script -s--rwed
#   comment  one.txt two.txt (EOCD behind a 2000-byte comment)
#   corrupt  6 entries, then "Can't read" (damaged central directory)
#   dos      subdir, hidden h---rwed, plain ----rwed, readonly ----r-e-
#   Folder   a drawer (inside.txt), not an archive
#   many     300 items (unsorted); last page ends with f000.txt
#   mixed    docs, src (implied), a_very_lon.., locked ----r---,
#            packed.txt 4400, readme.txt ----rw-d, tool ----rwed
#   notzip   "(cannot read this directory)"
. (Join-Path $PSScriptRoot 'common.ps1')
function Step([string]$Key, [int]$N, [int]$Wait = 10) { for ($i = 0; $i -lt $N; $i++) { Send-Keys $Key; Start-Sleep $Wait } }

Start-Uae
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
Send-Keys 'APPS+3'; Start-Sleep 2
Send-Keys DOWN; Start-Sleep 15             # FILEMANAGER:
Send-Keys RIGHT; Start-Sleep 10
Step DOWN 3 7; Start-Sleep 10              # ZipTest
Send-Keys RIGHT; Start-Sleep 20            # archives become tree nodes
Shot 't61_0_ziptest'
$names = 'amiga','comment','corrupt','dos','folder','many','mixed'
$waits = 25, 20, 20, 20, 20, 60, 25
for ($i = 0; $i -lt 7; $i++) { Send-Keys DOWN; Start-Sleep $waits[$i]; Shot ('t61_1_' + $names[$i]) }

# Inside mixed.zip: explicit docs/, implied src/ and src/lib/.
Send-Keys RIGHT; Start-Sleep 20
Send-Keys DOWN; Start-Sleep 20
Shot 't61_2_docs'                          # a.txt 6, b.txt 300
Send-Keys DOWN; Start-Sleep 20
Send-Keys RIGHT; Start-Sleep 20
Send-Keys DOWN; Start-Sleep 20
Shot 't61_3_src_lib'                       # x.c, y.c
Send-Keys DOWN; Start-Sleep 20
Shot 't61_4_notzip'

# Open an archive from the pane like a drawer (focus stays in the pane).
Send-Keys LEFT; Start-Sleep 25             # tree: ZipTest
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN 6; Start-Sleep 2            # mixed.zip
Send-Keys RETURN; Start-Sleep 25
Shot 't61_5_open_from_pane'

# Read-only location; stored entry copies out byte-exact (clipboard).
Send-Keys DOWN 5; Start-Sleep 2            # readme.txt
Send-Keys 'APPS+i'; Start-Sleep 3
Shot 't61_6_attrs'                         # "Attributes not supported here"
Send-Keys 'APPS+c'; Start-Sleep 3
Send-Keys TAB; Start-Sleep 1
Step UP 7; Start-Sleep 8                   # tree: ZipTest
Send-Keys 'APPS+v'; Start-Sleep 25
Shot 't61_7_paste'                         # "Pasted 1 of 1", readme.txt ----rw-d

# Deflated entry: refused cleanly until inflate (6.2).
Step DOWN 7; Start-Sleep 10                # mixed.zip
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN 4; Start-Sleep 2            # packed.txt
Send-Keys 'APPS+c'; Start-Sleep 3
Send-Keys TAB; Start-Sleep 1
Step UP 7; Start-Sleep 8
Send-Keys 'APPS+v'; Start-Sleep 20
Shot 't61_8_packed'                        # "Pasted 0 of 1 - not supported"

# 300 entries: page to the end, the pane re-streams its cache window.
Step DOWN 6; Start-Sleep 45                # many.zip
Send-Keys TAB; Start-Sleep 1
for ($i = 0; $i -lt 20; $i++) { Send-Keys 'LSHIFT+DOWN'; Start-Sleep 2 }
Start-Sleep 60
Shot 't61_9_many_end'
"done"
