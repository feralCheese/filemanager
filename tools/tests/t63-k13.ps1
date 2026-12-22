# Task 6.3 verification on KS1.3 (A500-512K.uae), stock speed, hands-off:
# create a ZIP from a selection, test it, extract it again, test damaged
# archives, cancel a pack, and carry protection bits through.
# Needs the floppy from make-adf.ps1 with ZipTest (make-test-zips.py).
# Restarts WinUAE (twice). Typing starts ~60 s after each launch; the whole
# script runs ~25 minutes. Afterwards, on the host:
#   python -I check-pack.py Test.zip --extracted ZipTest   (after part 1)
#   python -I check-pack.py Prot.zip --extracted ZipTest   (after part 2)
#   python -I check-pack.py Cancel.zip                     (after part 1)
param([switch]$Part2Only)
. (Join-Path $PSScriptRoot 'common.ps1')
function Boot-Root { # details view, tree on FILEMANAGER:
  Start-Uae
  Ensure-Capture
  Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
  Send-Keys 'APPS+3'; Start-Sleep 2
  Send-Keys DOWN; Start-Sleep 20
}

if (-not $Part2Only) {
  # Part 1: everything on FILEMANAGER: -> Test.zip (C, S, ZipTest with all
  # its archives and the drawer Folder.zip, filemanager.exe).
  Boot-Root
  Send-Keys TAB; Start-Sleep 1
  Send-Keys 'APPS+a'; Start-Sleep 2
  Send-Keys 'APPS+p'; Start-Sleep 4         # Create Archive (prefilled)
  Send-Keys 'APPS+x'; Send-Text 'Test.zip'; Send-Keys RETURN; Start-Sleep 240
  Shot 't63_1_packed'                       # "Packed 4 of 4"
  # Pane: C S ZipTest filemanager.exe Test.zip
  Send-Keys DOWN 4; Start-Sleep 2
  Send-Keys 'APPS+y'; Start-Sleep 170       # Test Archive
  Shot 't63_2_tested'                       # "Test OK: 15 files intact"
  Send-Keys RETURN; Start-Sleep 30          # open Test.zip
  Send-Keys 'APPS+a'; Start-Sleep 2
  Send-Keys 'APPS+t'; Start-Sleep 2         # Copy To: tree C S Test.zip ZipTest
  Send-Keys DOWN; Start-Sleep 1
  Send-Keys RETURN; Start-Sleep 270
  Shot 't63_3_extracted'                    # "Copied 4 of 4"
  # Damaged archives. ZipTest pane: C Folder.zip S ZipTest amiga comment
  # corrupt crcbad deflate dos filemanager.exe inflbad many mixed notzip
  Send-Keys DOWN; Start-Sleep 30
  Send-Keys TAB; Start-Sleep 1
  Send-Keys DOWN 7; Start-Sleep 2; Send-Keys 'APPS+y'; Start-Sleep 40
  Shot 't63_4_crcbad'                       # "Test: dynamic.txt - damaged archive"
  Send-Keys DOWN 4; Start-Sleep 2; Send-Keys 'APPS+y'; Start-Sleep 40
  Shot 't63_5_inflbad'
  Send-Keys UP 5; Start-Sleep 2; Send-Keys 'APPS+y'; Start-Sleep 30
  Shot 't63_6_corrupt'                      # "Test: docs - damaged archive"
  # Cancel: C + filemanager.exe -> Cancel.zip, Esc while the exe packs.
  Send-Keys TAB; Start-Sleep 1
  for ($i = 0; $i -lt 3; $i++) { Send-Keys UP; Start-Sleep 10 }  # FILEMANAGER:
  Start-Sleep 10
  Send-Keys TAB; Start-Sleep 1
  Send-Keys SPACE; Start-Sleep 1            # C
  Send-Keys 'LCTRL+DOWN' 3; Start-Sleep 1
  Send-Keys SPACE; Start-Sleep 1            # filemanager.exe
  Send-Keys 'APPS+p'; Start-Sleep 4
  Send-Keys 'APPS+x'; Send-Text 'Cancel.zip'; Send-Keys RETURN; Start-Sleep 25
  Send-Keys ESC; Start-Sleep 25
  Shot 't63_7_cancelled'                    # "Packed 1 of 2 - cancelled"
}

# Part 2 (fresh floppy contents in WinUAE): protection bits through an
# archive and back, and the "not an archive" path.
Boot-Root
Send-Keys RIGHT; Start-Sleep 10
Send-Keys DOWN; Start-Sleep 15              # C
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN; Start-Sleep 2               # cls
Send-Keys 'APPS+i'; Start-Sleep 4
Send-Text 'spd'; Send-Keys RETURN; Start-Sleep 10
Shot 't63_8_cls_prot'                       # cls -sp-rwe-
Send-Keys TAB; Start-Sleep 1
Send-Keys LEFT; Start-Sleep 20              # FILEMANAGER:
Send-Keys TAB; Start-Sleep 1
Send-Keys SPACE; Start-Sleep 1              # C
Send-Keys 'APPS+p'; Start-Sleep 4
Send-Keys 'APPS+x'; Send-Text 'Prot.zip'; Send-Keys RETURN; Start-Sleep 40
Shot 't63_9_prot_packed'
Send-Keys TAB; Start-Sleep 1
for ($i = 0; $i -lt 4; $i++) { Send-Keys DOWN; Start-Sleep 12 }  # ZipTest
Start-Sleep 15
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN 10; Start-Sleep 2            # notzip.zip
Send-Keys 'APPS+y'; Start-Sleep 20
Shot 't63_10_notzip'                        # "Test: notzip.zip - damaged archive"
Send-Keys TAB; Start-Sleep 1
for ($i = 0; $i -lt 2; $i++) { Send-Keys UP; Start-Sleep 12 }    # Prot.zip
Start-Sleep 10
Send-Keys 'APPS+a'; Start-Sleep 2
Send-Keys 'APPS+t'; Start-Sleep 2
Send-Keys DOWN 2; Start-Sleep 1             # ZipTest
Send-Keys RETURN; Start-Sleep 40
Shot 't63_11_prot_extracted'
"done - run check-pack.py Prot.zip --extracted ZipTest"
